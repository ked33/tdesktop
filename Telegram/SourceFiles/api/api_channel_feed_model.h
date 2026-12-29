#pragma once

#include "data/data_msg_id.h"
#include "data/data_messages.h"

#include <QtCore/QString>
#include <deque>
#include <optional>
#include <set>
#include <vector>

namespace Api {

struct FeedAddress {
	PeerId id;
	QString username;
	int message = 0;
};

[[nodiscard]] FeedAddress ParseFeedAddress(QString text);

struct FeedWebPage {
	int first = 0;
	int last = 0;
	bool previous = false;
	bool next = false;
};

[[nodiscard]] FeedWebPage FeedPageAround(int message, int page = 0);

struct FeedUnread {
	struct Range {
		int first = 0;
		int last = 0;
	};

	int baseline = -1;
	int count = 0;
	std::vector<Range> covered;

	bool record(int first, int last, const std::vector<int> &posts);
};

struct FeedCount {
	int local = 0;
	std::optional<int> joined;

	[[nodiscard]] int displayed() const {
		return joined.value_or(local);
	}
	[[nodiscard]] bool markable() const {
		return joined.value_or(0) > 0;
	}
};

struct FeedSource {
	PeerId id;
	QString title;
	QString username;
	uint64 accessHash = 0;
	bool group = false;
	FeedUnread unread;

	[[nodiscard]] bool tracksUnread(bool preview) const {
		return !preview && !group;
	}

	[[nodiscard]] FeedCount counts(std::optional<int> joined) const {
		return group ? FeedCount() : FeedCount{ unread.count, joined };
	}
};

struct FeedOffset {
	int id = 0;
	TimeId date = 0;

	[[nodiscard]] int requestId(bool newer) const;
	[[nodiscard]] static FeedOffset Around(
		Data::MessagePosition anchor,
		PeerId peer,
		bool newer);
	[[nodiscard]] static FeedOffset ResumeAt(MsgId id, bool newer);
};

struct FeedPost {
	Data::MessagePosition position;
	uint64 album = 0;
};

enum class FeedDirection {
	None,
	Older,
	Newer,
};

class FeedWindow final {
public:
	static constexpr auto kLimit = 240;
	static constexpr auto kBatch = 30;

	[[nodiscard]] const std::deque<FeedPost> &posts() const;
	[[nodiscard]] bool contains(FullMsgId id) const;
	bool remove(FullMsgId id);
	[[nodiscard]] FeedDirection preload(
		Data::MessagePosition around,
		int before,
		int after,
		bool olderAvailable,
		bool newerAvailable) const;
	[[nodiscard]] std::vector<FullMsgId> insert(FeedPost post, bool newer);
	[[nodiscard]] Data::MessagesSlice slice(
		Data::MessagePosition around,
		int before,
		int after,
		bool olderAvailable,
		bool newerAvailable) const;

private:
	std::deque<FeedPost> _posts;
	std::set<FullMsgId> _ids;

};

}
