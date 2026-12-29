#include "api/api_channel_feed.h"

#include "data/data_channel.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "mtproto/facade.h"

#include <limits>

namespace Api {
namespace {

constexpr auto kBatch = FeedWindow::kBatch;
constexpr auto kParallel = 3;
constexpr auto kTimeout = crl::time(20000);

}

ChannelFeed::ChannelFeed(
	std::shared_ptr<ChannelFeedSettings> settings,
	std::optional<FeedSource> preview)
: _settings(std::move(settings))
, _session(_settings->session())
, _preview(std::move(preview))
, _timeout([=] { checkDeadlines(); })
, _api(&_session->mtp()) {
}

ChannelFeed::~ChannelFeed() {
	stop();
}

const FeedSource *ChannelFeed::preview() const {
	return _preview ? &*_preview : nullptr;
}

const FeedSource &ChannelFeed::sourceFor(PeerId id) const {
	return _preview ? *_preview : _settings->sources.at(id);
}

void ChannelFeed::stop() {
	++_generation;
	_lifetime.destroy();
	_timeout.cancel();
	for (const auto &[id, stream] : _streams) {
		if (stream.request) {
			_api.request(stream.request).cancel();
		}
	}
	_streams.clear();
	_remaining = 0;
	_queued = false;
	_publishing = false;
	_restoring = false;
	_window = FeedWindow();
	if (base::take(_dirty)) {
		_settings->saveProgress();
	}
}

void ChannelFeed::reset(Data::MessagePosition around) {
	stop();
	_around = around;
	_restoring = around && around != Data::MaxMessagePosition;
	const auto owner = &_session->data();
	const auto add = [&](PeerId id) {
		auto &stream = _streams[id];
		stream.newer.done = !_restoring;
		if (_restoring) {
			stream.older.offset = FeedOffset::Around(around, id, false);
			stream.newer.offset = FeedOffset::Around(around, id, true);
		} else if (const auto history = _settings->joined(id)) {
			if (const auto last = history->lastServerMessage()) {
				stream.older.bound = last->position();
			}
		}
	};
	if (_preview) {
		add(_preview->id);
	} else {
		const auto tab = _settings->category();
		for (const auto &[id, source] : _settings->sources) {
			if (!tab || tab->channels.contains(id)) {
				add(id);
			}
		}
	}
	if (_streams.empty()) {
		_restoring = false;
		return;
	}
	_atBottom = !_restoring;
	owner->newItemAdded() | rpl::on_next([=](not_null<HistoryItem*> item) {
		if (_streams.contains(item->history()->peer->id)) {
			addLive(item);
		}
	}, _lifetime);
	owner->itemRemoved() | rpl::on_next([=](not_null<const HistoryItem*> item) {
		if (_window.remove(item->fullId())) {
			queuePublish();
		}
	}, _lifetime);
}

bool ChannelFeed::available(bool newer) const {
	for (const auto &[id, stream] : _streams) {
		const auto &cursor = newer ? stream.newer : stream.older;
		if (!stream.failed && (!cursor.buffer.empty() || !cursor.done)) {
			return true;
		}
	}
	return false;
}

Data::MessagesSlice ChannelFeed::slice() const {
	const auto incomplete = waitSeconds() || ranges::any_of(_streams, [](const auto &pair) {
		return pair.second.failed;
	});
	return _window.slice(
		_around,
		_before,
		_after,
		incomplete || available(false),
		incomplete || available(true));
}

rpl::producer<Data::MessagesSlice> ChannelFeed::viewer(
		Data::MessagePosition around,
		int before,
		int after) {
	_around = around;
	_before = before;
	_after = after;
	return rpl::single(rpl::empty) | rpl::then(
		_slices.events()
	) | rpl::map([=] {
		if (!_queued) {
			_queued = true;
			const auto generation = _generation;
			crl::on_main(this, [=] {
				if (_generation == generation) {
					_queued = false;
					requestMore();
				}
			});
		}
		return slice();
	}) | rpl::filter([=](const Data::MessagesSlice &slice) {
		return !_restoring || waitSeconds();
	});
}

void ChannelFeed::requestMore() {
	if (loading() || waitSeconds() || _streams.empty()) {
		return;
	}
	const auto direction = _window.preload(
		_around,
		_before,
		_after,
		available(false),
		available(true));
	if (direction == FeedDirection::None) {
		return;
	}
	_newer = (direction == FeedDirection::Newer);
	_remaining = kBatch;
	for (auto &[id, stream] : _streams) {
		stream.skipped = 0;
	}
	pump();
}

void ChannelFeed::pump() {
	while (_remaining) {
		auto best = static_cast<Pending*>(nullptr);
		auto chosen = PeerId();
		auto count = 0;
		for (auto &[id, stream] : _streams) {
			const auto &buffer = (_newer ? stream.newer : stream.older).buffer;
			count += (stream.request != 0);
			if (stream.failed || buffer.empty()) {
				continue;
			}
			const auto &next = buffer.front();
			if (!best || (_newer
				? next.post.position < best->post.position
				: next.post.position > best->post.position)) {
				best = &(_newer ? stream.newer : stream.older).buffer.front();
				chosen = id;
			}
		}
		auto waiting = false;
		for (auto &[id, stream] : _streams) {
			auto &cursor = _newer ? stream.newer : stream.older;
			if (stream.failed || !cursor.buffer.empty() || cursor.done) {
				continue;
			}
			if (best && !stream.request && cursor.bound && (_newer
				? cursor.bound > best->post.position
				: cursor.bound < best->post.position)) {
				continue;
			}
			waiting = true;
			if (!stream.request && count < kParallel) {
				fetch(id, stream);
				++count;
			}
		}
		if (!waiting && best && best->post.album) {
			auto &stream = _streams.at(chosen);
			const auto &cursor = _newer ? stream.newer : stream.older;
			if (!cursor.done && cursor.buffer.back().post.album == best->post.album) {
				waiting = true;
				if (!stream.request) {
					fetch(chosen, stream);
				}
			}
		}
		if (waiting) {
			if (!_timeout.isActive()) {
				_timeout.callEach(1000);
				_changes.fire({});
			}
			return;
		} else if (!best) {
			break;
		}
		auto &stream = _streams.at(chosen);
		auto &cursor = _newer ? stream.newer : stream.older;
		const auto entry = std::move(cursor.buffer.front());
		cursor.buffer.pop_front();
		const auto id = entry.post.position.fullId;
		const auto history = _session->data().historyLoaded(chosen);
		if (_window.contains(id)
			|| (history && history->isMessageDeleted(id.msg))) {
			continue;
		}
		const auto item = _session->data().addNewMessage(
			entry.message,
			MessageFlags(),
			NewMessageType::Existing);
		if (item && item->isRegular() && !item->isService()) {
			insert(entry.post, _newer);
			if (_remaining > 1 || !entry.post.album || cursor.buffer.empty()
				|| cursor.buffer.front().post.album != entry.post.album) {
				--_remaining;
			}
		}
	}
	finish();
}

void ChannelFeed::finish() {
	if (_restoring && !_newer && !waitSeconds() && available(true)) {
		_newer = true;
		_remaining = kBatch;
		pump();
		return;
	}
	_restoring = false;
	_remaining = 0;
	_timeout.cancel();
	if (base::take(_dirty)) {
		_settings->saveProgress();
	}
	publish();
}

void ChannelFeed::queuePublish() {
	if (!_publishing) {
		_publishing = true;
		const auto generation = _generation;
		crl::on_main(this, [=] {
			if (_generation == generation && _publishing) {
				publish();
			}
		});
	}
}

void ChannelFeed::publish() {
	_publishing = false;
	_changes.fire({});
	_slices.fire({});
}

void ChannelFeed::insert(FeedPost post, bool newer) {
	const auto removed = _window.insert(post, newer);
	for (const auto id : removed) {
		auto &stream = _streams.at(id.peer);
		auto &opposite = newer ? stream.older : stream.newer;
		opposite = Cursor();
		opposite.offset = FeedOffset::ResumeAt(id.msg, !newer);
	}
}

void ChannelFeed::setAtBottom(bool atBottom) {
	_atBottom = atBottom;
}

void ChannelFeed::addLive(not_null<HistoryItem*> item) {
	const auto id = item->fullId();
	const auto channel = item->history()->peer->asChannel();
	if (!item->isRegular() || item->isService() || !IsServerMsgId(id.msg)
		|| !channel || !channel->amIn() || !FeedAccessible(channel)
		|| _window.contains(id)) {
		return;
	}
	auto &stream = _streams.at(id.peer);
	const auto &posts = _window.posts();
	const auto behind = _restoring || available(true)
		|| (posts.size() >= FeedWindow::kLimit && (!_atBottom || loading()));
	if (behind) {
		if (stream.newer.done && !posts.empty()) {
			stream.newer.done = false;
			stream.newer.offset = { stream.newest };
			if (!stream.newest) {
				stream.newer.offset.date = posts.back().position.date;
			}
			queuePublish();
		}
		return;
	}
	if (_atBottom) {
		_around = Data::MaxMessagePosition;
	}
	stream.newest = std::max(stream.newest, int(id.msg.bare));
	insert({ item->position(), item->groupId().raw() }, true);
	queuePublish();
}

void ChannelFeed::fetch(PeerId id, Stream &stream) {
	const auto &source = sourceFor(id);
	const auto channel = _session->data().channelLoaded(peerToChannel(id));
	const auto hash = (channel && channel->accessHash())
		? channel->accessHash()
		: source.accessHash;
	const auto &cursor = _newer ? stream.newer : stream.older;
	const auto limit = cursor.buffer.empty()
		? std::clamp(480 / int(_streams.size()), 2, 20)
		: 10;
	const auto generation = _generation;
	stream.deadline = crl::now() + kTimeout;
	stream.request = _api.request(MTPmessages_GetHistory(
		MTP_inputPeerChannel(MTP_long(peerToChannel(id).bare), MTP_long(hash)),
		MTP_int(cursor.offset.requestId(_newer)),
		MTP_int(cursor.offset.date),
		MTP_int(_newer ? -limit : 0),
		MTP_int(limit),
		MTP_int(0),
		MTP_int(0),
		MTP_long(0)
	)).done([=](const MTPmessages_Messages &result) {
		if (_generation == generation) {
			received(id, result);
		}
	}).fail([=](const MTP::Error &error) {
		if (_generation == generation) {
			failed(id, error);
		}
	}).handleFloodErrors().send();
}

void ChannelFeed::received(PeerId id, const MTPmessages_Messages &result) {
	auto &stream = _streams.at(id);
	stream.request = 0;
	auto &cursor = _newer ? stream.newer : stream.older;
	result.match([&](const MTPDmessages_messagesNotModified &) {
		stream.failed = true;
	}, [&](const auto &data) {
		const auto owner = &_session->data();
		owner->processUsers(data.vusers());
		owner->processChats(data.vchats());
		const auto channel = owner->channelLoaded(peerToChannel(id));
		if (!channel || !FeedAccessible(channel)) {
			stream.failed = true;
			return;
		}
		auto &source = _preview ? *_preview : _settings->sources.at(id);
		if (source.accessHash != channel->accessHash()
			|| source.username != channel->username()
			|| source.group != channel->isMegagroup()
			|| source.title != channel->name()) {
			source.accessHash = channel->accessHash();
			source.title = channel->name();
			source.username = channel->username();
			source.group = channel->isMegagroup();
			_dirty = !_preview;
		}
		const auto previous = cursor.offset.id;
		const auto had = cursor.buffer.size();
		const auto history = owner->historyLoaded(id);
		auto first = std::numeric_limits<int>::max();
		auto last = 0;
		const auto track = source.tracksUnread(_preview.has_value());
		auto posts = std::vector<int>();
		for (const auto &message : data.vmessages().v) {
			const auto msg = int(IdFromMessage(message).bare);
			if (msg <= 0 || (previous && (_newer ? msg <= previous : msg >= previous))) {
				continue;
			}
			if (message.type() != mtpc_messageEmpty && PeerFromMessage(message) != id) {
				continue;
			}
			first = std::min(first, msg);
			last = std::max(last, msg);
			if (message.type() != mtpc_message
				|| !DateFromMessage(message) || MsgId(msg) <= channel->availableMinId()
				|| (history && history->isMessageDeleted(msg))) {
				continue;
			}
			const auto full = FullMsgId(id, msg);
			const auto group = message.c_message().vgrouped_id();
			if (track && !channel->amIn()) {
				posts.push_back(msg);
			}
			if (!_window.contains(full)) {
				cursor.buffer.push_back({
					{ { full, DateFromMessage(message) }, group ? uint64(group->v) : 0 },
					message,
				});
			}
		}
		stream.newest = std::max(stream.newest, last);
		if (track && channel->amIn() && source.unread.baseline >= 0) {
			source.unread = FeedUnread();
			_dirty = true;
		} else if (track && !channel->amIn()) {
			if (source.unread.baseline < 0 && !previous && !cursor.offset.date) {
				source.unread.baseline = last;
				_dirty = true;
			} else if (last && source.unread.record(first, last, posts)) {
				_dirty = true;
			}
		}
		if (last && !_newer && cursor.offset.date && !stream.newer.done) {
			stream.newer.offset = { last };
		}
		cursor.offset.date = 0;
		if (!last) {
			cursor.done = true;
		} else {
			cursor.offset.id = _newer ? last : first;
			cursor.done = !_newer && first <= 1;
		}
		std::sort(cursor.buffer.begin(), cursor.buffer.end(), [=](
				const Pending &a,
				const Pending &b) {
			return _newer
				? a.post.position < b.post.position
				: a.post.position > b.post.position;
		});
		if (cursor.buffer.size() > had) {
			cursor.bound = cursor.buffer.back().post.position;
		} else if (!cursor.done && ++stream.skipped >= 3) {
			stream.failed = true;
		}
	});
	pump();
}

void ChannelFeed::resolve(PeerId id) {
	auto &stream = _streams.at(id);
	stream.resolved = true;
	stream.deadline = crl::now() + kTimeout;
	const auto generation = _generation;
	stream.request = _api.request(MTPcontacts_ResolveUsername(
		MTP_flags(0),
		MTP_string(sourceFor(id).username),
		MTP_string()
	)).done([=](const MTPcontacts_ResolvedPeer &result) {
		if (generation != _generation) {
			return;
		}
		const auto &data = result.c_contacts_resolvedPeer();
		auto &stream = _streams.at(id);
		stream.request = 0;
		_session->data().processChats(data.vchats());
		const auto channel = _session->data().channelLoaded(peerToChannel(id));
		stream.failed = (peerFromMTP(data.vpeer()) != id)
			|| !channel || !FeedAccessible(channel);
		pump();
	}).fail([=](const MTP::Error &error) {
		if (generation == _generation) {
			failed(id, error);
		}
	}).handleFloodErrors().send();
}

void ChannelFeed::failed(PeerId id, const MTP::Error &error) {
	auto &stream = _streams.at(id);
	stream.request = 0;
	if (MTP::IsFloodError(error)) {
		const auto seconds = std::max(error.type().section('_', -1).toInt(), 1);
		_floodUntil = crl::now() + crl::time(seconds) * 1000;
		for (auto &[peer, other] : _streams) {
			if (other.request) {
				_api.request(base::take(other.request)).cancel();
			}
		}
		finish();
	} else if (!stream.resolved && error.code() == 400
		&& !sourceFor(id).username.isEmpty()) {
		resolve(id);
	} else {
		stream.failed = true;
		pump();
	}
}

void ChannelFeed::checkDeadlines() {
	const auto now = crl::now();
	auto retry = false;
	for (auto &[id, stream] : _streams) {
		if (stream.request && stream.deadline <= now) {
			_api.request(base::take(stream.request)).cancel();
			stream.failed = true;
			retry = true;
		}
	}
	if (!retry) {
		return;
	}
	if (_session->mtp().dcstate() != MTP::ConnectedState) {
		for (auto &[id, stream] : _streams) {
			const auto &cursor = _newer ? stream.newer : stream.older;
			if (!stream.request && cursor.buffer.empty() && !cursor.done) {
				stream.failed = true;
			}
		}
	}
	pump();
}

rpl::producer<> ChannelFeed::changes() const {
	return _changes.events();
}

bool ChannelFeed::loading() const {
	return _remaining != 0;
}

bool ChannelFeed::empty() const {
	return _window.posts().empty();
}

QStringList ChannelFeed::failures() const {
	auto result = QStringList();
	for (const auto &[id, stream] : _streams) {
		if (stream.failed) {
			result.push_back(sourceFor(id).title);
		}
	}
	return result;
}

int ChannelFeed::waitSeconds() const {
	return int(std::max(crl::time(0), _floodUntil - crl::now() + 999) / 1000);
}

}
