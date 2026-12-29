#pragma once

#include "api/api_channel_feed_model.h"

#include <rpl/event_stream.h>
#include <map>

class ChannelData;
class History;

namespace Main {
class Session;
}

namespace Api {

struct FeedSource {
	PeerId id;
	QString title;
	QString username;
	uint64 accessHash = 0;
	FeedUnread unread;
};

struct FeedCategory {
	QString id;
	QString name;
	QString emoji;
	std::set<PeerId> channels;
};

[[nodiscard]] bool FeedAccessible(not_null<ChannelData*> channel);
[[nodiscard]] FeedSource FeedSourceFrom(not_null<ChannelData*> channel);

class ChannelFeedSettings final {
public:
	explicit ChannelFeedSettings(not_null<Main::Session*> session);

	[[nodiscard]] not_null<Main::Session*> session() const;
	[[nodiscard]] const FeedCategory *category() const;
	[[nodiscard]] bool selected(PeerId id) const;
	[[nodiscard]] History *joined(PeerId id) const;
	[[nodiscard]] std::vector<PeerId> markable() const;
	[[nodiscard]] int unreadCount() const;
	[[nodiscard]] rpl::producer<int> badge() const;
	[[nodiscard]] rpl::producer<> changes() const;
	void save(bool tabs);
	void saveProgress();
	void select(QString id);

	std::map<PeerId, FeedSource> sources;
	std::vector<FeedCategory> categories;
	QString current;
	bool wide = true;
	bool counter = true;

private:
	[[nodiscard]] FeedCount counts(const FeedSource &source) const;
	void loadCategories();
	void writeSources();

	const not_null<Main::Session*> _session;
	rpl::event_stream<> _changes;
	rpl::event_stream<> _counts;
	rpl::lifetime _lifetime;

};

}
