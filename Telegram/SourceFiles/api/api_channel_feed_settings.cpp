#include "api/api_channel_feed_settings.h"

#include "core/enhanced_settings.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_session.h"
#include "history/history.h"
#include "main/main_session.h"
#include "storage/storage_account.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>

namespace Api {
namespace {

PeerId ReadId(QJsonValue raw) {
	const auto id = PeerId(raw.toString().toULongLong());
	return peerIsChannel(id) && peerToChannel(id) ? id : PeerId();
}

}

bool FeedAccessible(not_null<ChannelData*> channel) {
	return !channel->isCommunity()
		&& !channel->isMonoforum()
		&& (channel->isBroadcast()
			|| (channel->isMegagroup()
				&& channel->hasUsername()
				&& !channel->username().isEmpty()))
		&& !channel->isForbidden()
		&& (channel->amIn() || channel->isPublic())
		&& channel->computeUnavailableReason().isEmpty()
		&& channel->accessHash();
}

FeedSource FeedSourceFrom(not_null<ChannelData*> channel) {
	return {
		.id = channel->id,
		.title = channel->name(),
		.username = channel->username(),
		.accessHash = channel->accessHash(),
		.group = channel->isMegagroup(),
	};
}

ChannelFeedSettings::ChannelFeedSettings(not_null<Main::Session*> session)
: _session(session) {
	const auto data = QJsonDocument::fromJson(
		session->local().readChannelFeed(false)).object();
	wide = data.value(u"wide"_q).toBool(true);
	counter = data.value(u"counter"_q).toBool(true);
	for (const auto &raw : data.value(u"sources"_q).toArray()) {
		const auto item = raw.toObject();
		const auto id = ReadId(item.value(u"id"_q));
		if (!id) {
			continue;
		}
		auto &source = sources[id];
		source.id = id;
		source.title = item.value(u"title"_q).toString();
		source.username = item.value(u"username"_q).toString();
		source.accessHash = item.value(u"access"_q).toString().toULongLong();
		source.group = item.value(u"group"_q).toBool();
		if (source.group) {
			continue;
		}
		source.unread.baseline = item.value(u"baseline"_q).toInt(-1);
		source.unread.count = item.value(u"unread"_q).toInt();
		for (const auto &entry : item.value(u"covered"_q).toArray()) {
			const auto pair = entry.toArray();
			if (pair.size() == 2) {
				source.unread.covered.push_back({
					pair.at(0).toInt(),
					pair.at(1).toInt(),
				});
			}
		}
	}
	loadCategories();
	EnhancedSettings::ChannelFeedChanges(
	) | rpl::on_next([=] {
		loadCategories();
		_changes.fire({});
	}, _lifetime);
}

void ChannelFeedSettings::loadCategories() {
	categories.clear();
	current.clear();
	if (!EnhancedSettings::ChannelFeedCategoriesEnabled()) {
		return;
	}
	const auto data = QJsonDocument::fromJson(
		_session->local().readChannelFeed(true)).object();
	for (const auto &raw : data.value(u"tabs"_q).toArray()) {
		const auto item = raw.toObject();
		auto tab = FeedCategory{
			.id = item.value(u"id"_q).toString(),
			.name = item.value(u"name"_q).toString(),
			.emoji = item.value(u"emoji"_q).toString(),
		};
		for (const auto &value : item.value(u"channels"_q).toArray()) {
			if (const auto id = ReadId(value); sources.contains(id)) {
				tab.channels.emplace(id);
			}
		}
		categories.push_back(std::move(tab));
	}
	current = data.value(u"current"_q).toString();
	if (!category()) {
		current.clear();
	}
}

not_null<Main::Session*> ChannelFeedSettings::session() const {
	return _session;
}

const FeedCategory *ChannelFeedSettings::category() const {
	const auto i = ranges::find(categories, current, &FeedCategory::id);
	return (i == end(categories)) ? nullptr : &*i;
}

bool ChannelFeedSettings::selected(PeerId id) const {
	const auto tab = category();
	return sources.contains(id) && (!tab || tab->channels.contains(id));
}

History *ChannelFeedSettings::joined(PeerId id) const {
	const auto history = _session->data().historyLoaded(id);
	const auto channel = history ? history->peer->asBroadcast() : nullptr;
	return (channel && channel->amIn()) ? history : nullptr;
}

FeedCount ChannelFeedSettings::counts(const FeedSource &source) const {
	if (const auto history = joined(source.id)) {
		return source.counts(history->unreadCount());
	}
	const auto channel = _session->data().channelLoaded(peerToChannel(source.id));
	return (channel && channel->amIn()) ? FeedCount() : source.counts(std::nullopt);
}

std::vector<PeerId> ChannelFeedSettings::markable() const {
	auto result = std::vector<PeerId>();
	for (const auto &[id, source] : sources) {
		if (!source.group && selected(id) && counts(source).markable()) {
			result.push_back(id);
		}
	}
	return result;
}

int ChannelFeedSettings::unreadCount() const {
	auto result = 0;
	const auto tab = category();
	for (const auto &[id, source] : sources) {
		if (!source.group && (!tab || tab->channels.contains(id))) {
			result += counts(source).displayed();
		}
	}
	return result;
}

rpl::producer<int> ChannelFeedSettings::badge() const {
	const auto counted = [=](PeerId id) {
		const auto i = sources.find(id);
		return i != sources.end() && !i->second.group && selected(id);
	};
	return rpl::single(rpl::empty) | rpl::then(rpl::merge(
		_changes.events(),
		_counts.events(),
		_session->changes().peerUpdates(Data::PeerUpdate::Flag::ChannelAmIn)
			| rpl::filter([=](const Data::PeerUpdate &update) {
				return counted(update.peer->id);
			}) | rpl::to_empty,
		_session->changes().historyUpdates(Data::HistoryUpdate::Flag::UnreadView)
			| rpl::filter([=](const Data::HistoryUpdate &update) {
				return counted(update.history->peer->id);
			}) | rpl::to_empty
	)) | rpl::map([=] {
		return counter ? unreadCount() : 0;
	}) | rpl::distinct_until_changed();
}

rpl::producer<> ChannelFeedSettings::changes() const {
	return _changes.events();
}

void ChannelFeedSettings::writeSources() {
	auto array = QJsonArray();
	for (const auto &[id, source] : sources) {
		auto covered = QJsonArray();
		for (const auto &range : source.unread.covered) {
			covered.push_back(QJsonArray{ range.first, range.last });
		}
		array.push_back(QJsonObject{
			{ u"id"_q, QString::number(id.value) },
			{ u"title"_q, source.title },
			{ u"group"_q, source.group },
			{ u"username"_q, source.username },
			{ u"access"_q, QString::number(source.accessHash) },
			{ u"baseline"_q, source.unread.baseline },
			{ u"unread"_q, source.unread.count },
			{ u"covered"_q, covered },
		});
	}
	_session->local().writeChannelFeed(false, QJsonDocument(QJsonObject{
		{ u"sources"_q, array },
		{ u"wide"_q, wide },
		{ u"counter"_q, counter },
	}).toJson(QJsonDocument::Compact));
}

void ChannelFeedSettings::saveProgress() {
	writeSources();
	_counts.fire({});
}

void ChannelFeedSettings::select(QString id) {
	if (id != current) {
		current = std::move(id);
		save(true);
	}
}

void ChannelFeedSettings::save(bool tabs) {
	if (!tabs) {
		writeSources();
	}
	if (EnhancedSettings::ChannelFeedCategoriesEnabled()) {
		auto array = QJsonArray();
		for (auto &tab : categories) {
			auto ids = QJsonArray();
			std::erase_if(tab.channels, [&](PeerId id) {
				return !sources.contains(id);
			});
			for (const auto id : tab.channels) {
				ids.push_back(QString::number(id.value));
			}
			array.push_back(QJsonObject{
				{ u"id"_q, tab.id },
				{ u"name"_q, tab.name },
				{ u"emoji"_q, tab.emoji },
				{ u"channels"_q, ids },
			});
		}
		if (!category()) {
			current.clear();
		}
		_session->local().writeChannelFeed(true, QJsonDocument(QJsonObject{
			{ u"tabs"_q, array },
			{ u"current"_q, current },
		}).toJson(QJsonDocument::Compact));
	}
	_changes.fire({});
}

}
