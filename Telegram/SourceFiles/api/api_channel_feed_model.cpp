#include "api/api_channel_feed_model.h"

#include <QtCore/QRegularExpression>
#include <algorithm>
#include <limits>

namespace Api {
namespace {

bool SameAlbum(const FeedPost &a, const FeedPost &b) {
	return a.album
		&& a.album == b.album
		&& a.position.fullId.peer == b.position.fullId.peer;
}

}

FeedAddress ParseFeedAddress(QString text) {
	text = text.trimmed();
	if (text.startsWith(u"-100"_q)) {
		const auto number = text.toLongLong();
		if (number < -1000000000000LL
			&& number >= -1000000000000LL - int64(PeerId::kChatTypeMask)) {
			return { .id = peerFromBotApiChatId(number) };
		}
		return {};
	}
	static const auto expression = QRegularExpression(
		u"^(?:(?:https?://)?t\\.me/(?:s/)?([a-z][a-z0-9_]{0,31})"_q
		+ u"(?:/([1-9][0-9]*)(?:/([1-9][0-9]*))?)?/?(?:[?#][^\\s]*)?"_q
		+ u"|@?([a-z][a-z0-9_]{0,31}))$"_q,
		QRegularExpression::CaseInsensitiveOption);
	const auto match = expression.match(text);
	const auto name = match.captured(match.capturedLength(1) ? 1 : 4).toLower();
	if (name.isEmpty() || name == u"c"_q || name == u"joinchat"_q) {
		return {};
	}
	auto message = 0;
	for (const auto part : { 2, 3 }) {
		if (match.capturedLength(part)) {
			message = match.captured(part).toInt();
			if (message <= 0 || message == std::numeric_limits<int>::max()) {
				return {};
			}
		}
	}
	return { .username = name, .message = message };
}

FeedWebPage FeedPageAround(int message, int page) {
	constexpr auto kMax = std::numeric_limits<int>::max() - 1;
	const auto center = message + int64(page) * 5;
	if (message <= 0 || message > kMax || center < -1 || center > int64(kMax) + 2) {
		return {};
	}
	return {
		.first = int(std::max<int64>(1, center - 2)),
		.last = int(std::min<int64>(kMax, center + 2)),
		.previous = (center > 3),
		.next = (center + 2 < kMax),
	};
}

bool FeedUnread::record(
		int first,
		int last,
		const std::vector<int> &posts) {
	if (baseline < 0 || last <= baseline || last < first) {
		return false;
	}
	auto sorted = posts;
	std::sort(sorted.begin(), sorted.end());
	auto changed = false;
	for (const auto id : sorted) {
		if (id <= baseline || id < first || id > last) {
			continue;
		}
		auto i = std::lower_bound(
			covered.begin(),
			covered.end(),
			id,
			[](Range range, int value) { return range.last < value; });
		if (i != covered.end() && i->first <= id) {
			continue;
		}
		if (i != covered.begin() && (i - 1)->last == id - 1) {
			(i - 1)->last = id;
			if (i != covered.end() && i->first - 1 == id) {
				(i - 1)->last = i->last;
				covered.erase(i);
			}
		} else if (i != covered.end() && i->first - 1 == id) {
			i->first = id;
		} else {
			covered.insert(i, Range{ id, id });
		}
		++count;
		changed = true;
	}
	return changed;
}

int FeedOffset::requestId(bool newer) const {
	return (newer && !date && id < std::numeric_limits<int>::max()) ? id + 1 : id;
}

FeedOffset FeedOffset::Around(
		Data::MessagePosition anchor,
		PeerId peer,
		bool newer) {
	if (peer == anchor.fullId.peer) {
		return { int(anchor.fullId.msg.bare) + (newer ? 0 : 1) };
	}
	return { 0, anchor.date + (peer < anchor.fullId.peer ? 1 : 0) };
}

FeedOffset FeedOffset::ResumeAt(MsgId id, bool newer) {
	return { int(id.bare) + (newer ? -1 : 1) };
}

FeedDirection FeedWindow::preload(
		Data::MessagePosition around,
		int before,
		int after,
		bool olderAvailable,
		bool newerAvailable) const {
	const auto pivot = std::lower_bound(
		_posts.begin(),
		_posts.end(),
		around,
		[](const FeedPost &post, Data::MessagePosition at) {
			return post.position < at;
		});
	const auto left = int(pivot - _posts.begin());
	const auto right = int(_posts.end() - pivot);
	constexpr auto limit = kLimit / 2 - kBatch;
	if (left <= std::min(before, limit) && olderAvailable) {
		return FeedDirection::Older;
	} else if (right <= std::min(after + 1, limit) && newerAvailable) {
		return FeedDirection::Newer;
	}
	return FeedDirection::None;
}

const std::deque<FeedPost> &FeedWindow::posts() const {
	return _posts;
}

bool FeedWindow::contains(FullMsgId id) const {
	return _ids.contains(id);
}

bool FeedWindow::remove(FullMsgId id) {
	if (!_ids.erase(id)) {
		return false;
	}
	std::erase_if(_posts, [&](const FeedPost &post) {
		return post.position.fullId == id;
	});
	return true;
}

std::vector<FullMsgId> FeedWindow::insert(FeedPost post, bool newer) {
	auto removed = std::vector<FullMsgId>();
	if (!_ids.emplace(post.position.fullId).second) {
		return removed;
	}
	const auto where = std::lower_bound(
		_posts.begin(),
		_posts.end(),
		post,
		[](const FeedPost &a, const FeedPost &b) {
			return a.position < b.position;
		});
	_posts.insert(where, post);
	if (int(_posts.size()) > kLimit) {
		const auto edge = [&]() -> const FeedPost & {
			return newer ? _posts.front() : _posts.back();
		};
		const auto first = edge();
		do {
			const auto id = edge().position.fullId;
			removed.push_back(id);
			_ids.erase(id);
			if (newer) {
				_posts.pop_front();
			} else {
				_posts.pop_back();
			}
		} while (!_posts.empty() && SameAlbum(first, edge()));
	}
	return removed;
}

Data::MessagesSlice FeedWindow::slice(
		Data::MessagePosition around,
		int before,
		int after,
		bool olderAvailable,
		bool newerAvailable) const {
	auto result = Data::MessagesSlice();
	const auto size = int(_posts.size());
	auto start = 0;
	auto finish = size;
	if (size) {
		const auto i = std::lower_bound(
			_posts.begin(),
			_posts.end(),
			around,
			[](const FeedPost &post, Data::MessagePosition position) {
				return post.position < position;
			});
		const auto index = std::min(int(i - _posts.begin()), size - 1);
		result.nearestToAround = _posts[index].position.fullId;
		start = std::max(0, index - before);
		finish = std::min(size, index + after + 1);
		while (start && SameAlbum(_posts[start - 1], _posts[start])) {
			--start;
		}
		while (finish < size && SameAlbum(_posts[finish - 1], _posts[finish])) {
			++finish;
		}
		for (auto j = start; j < finish; ++j) {
			result.ids.push_back(_posts[j].position.fullId);
		}
	}
	if (!olderAvailable) {
		result.skippedBefore = start;
	}
	if (!newerAvailable) {
		result.skippedAfter = size - finish;
	}
	if (!olderAvailable && !newerAvailable) {
		result.fullCount = size;
	}
	return result;
}

}
