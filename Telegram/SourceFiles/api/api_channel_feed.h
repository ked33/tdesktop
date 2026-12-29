#pragma once

#include "api/api_channel_feed_settings.h"
#include "base/timer.h"
#include "base/weak_ptr.h"
#include "mtproto/sender.h"
#include "scheme.h"

class HistoryItem;

namespace Api {

class ChannelFeed final : public base::has_weak_ptr {
public:
	ChannelFeed(
		std::shared_ptr<ChannelFeedSettings> settings,
		std::optional<FeedSource> preview);
	[[nodiscard]] const FeedSource *preview() const;
	~ChannelFeed();

	void reset(Data::MessagePosition around);
	void stop();
	void setAtBottom(bool atBottom);
	[[nodiscard]] rpl::producer<Data::MessagesSlice> viewer(
		Data::MessagePosition around,
		int before,
		int after);
	[[nodiscard]] rpl::producer<> changes() const;
	[[nodiscard]] bool loading() const;
	[[nodiscard]] bool empty() const;
	[[nodiscard]] QStringList failures() const;
	[[nodiscard]] int waitSeconds() const;

private:
	struct Pending {
		FeedPost post;
		MTPMessage message;
	};
	struct Cursor {
		std::deque<Pending> buffer;
		FeedOffset offset;
		Data::MessagePosition bound;
		bool done = false;
	};
	struct Stream {
		Cursor older;
		Cursor newer;
		int newest = 0;
		mtpRequestId request = 0;
		crl::time deadline = 0;
		int skipped = 0;
		bool failed = false;
		bool resolved = false;
	};

	[[nodiscard]] const FeedSource &sourceFor(PeerId id) const;
	[[nodiscard]] bool available(bool newer) const;
	[[nodiscard]] Data::MessagesSlice slice() const;
	void requestMore();
	void pump();
	void finish();
	void fetch(PeerId id, Stream &stream);
	void received(PeerId id, const MTPmessages_Messages &result);
	void failed(PeerId id, const MTP::Error &error);
	void resolve(PeerId id);
	void checkDeadlines();
	void insert(FeedPost post, bool newer);
	void addLive(not_null<HistoryItem*> item);
	void publish();
	void queuePublish();

	const std::shared_ptr<ChannelFeedSettings> _settings;
	const not_null<Main::Session*> _session;
	std::optional<FeedSource> _preview;
	FeedWindow _window;
	std::map<PeerId, Stream> _streams;
	Data::MessagePosition _around;
	int _before = 0;
	int _after = 0;
	int _remaining = 0;
	bool _newer = false;
	bool _atBottom = true;
	bool _restoring = false;
	bool _publishing = false;
	bool _dirty = false;
	bool _queued = false;
	uint64 _generation = 0;
	crl::time _floodUntil = 0;
	base::Timer _timeout;
	rpl::event_stream<> _changes;
	rpl::event_stream<> _slices;
	rpl::lifetime _lifetime;
	MTP::Sender _api;

};

}
