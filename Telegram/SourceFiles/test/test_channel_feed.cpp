#include "api/api_channel_feed_model.h"

#include <cstdlib>
#include <iostream>
#include <limits>

namespace {

using namespace Api;

void Check(bool passed, const char *what) {
	if (!passed) {
		std::cerr << what << '\n';
		std::exit(1);
	}
}

PeerId Channel(int index) {
	return peerFromChannel(ChannelId(index));
}

FeedPost Post(int id, int channel = 1, uint64 album = 0) {
	return { { FullMsgId(Channel(channel), id), TimeId(id) }, album };
}

void Addresses() {
	Check(ParseFeedAddress(u"-1001002053386"_q).id == Channel(1002053386),
		"Bot API channel ID");
	for (const auto &address : {
		u"appinn"_q,
		u" @Appinn "_q,
		u"https://t.me/appinn"_q,
		u"t.me/appinn/123"_q,
		u"https://t.me/s/appinn/123?single"_q,
	}) {
		Check(ParseFeedAddress(address).username == u"appinn"_q,
			"username normalization");
	}
	for (const auto &address : {
		u"t.me/+private"_q,
		u"t.me/joinchat/123"_q,
		u"t.me/appinn/0"_q,
		u"t.me/appinn/-1"_q,
		u"t.me/appinn/2147483647"_q,
		u"t.me/appinn/987654321012345"_q,
		u"t.me/appinn/0/11"_q,
		u"t.me/appinn/2/3/4"_q,
		u"https://example.com/appinn"_q,
		u"t.me/c/123/456"_q,
		u"-1000000000000"_q,
		u"-100123"_q,
		u"@bad name"_q,
	}) {
		const auto parsed = ParseFeedAddress(address);
		Check(!parsed.id && parsed.username.isEmpty(), "invalid address");
	}
}

void Preview() {
	Check(ParseFeedAddress(u"t.me/appinn/12/34?single"_q).message == 34,
		"topic message");
	Check(ParseFeedAddress(u"https://t.me/s/appinn/9"_q).message == 9,
		"public post");
	Check(!ParseFeedAddress(u"@appinn"_q).message, "latest");
	constexpr auto kMax = std::numeric_limits<int>::max() - 1;
	const auto low = FeedPageAround(1);
	const auto high = FeedPageAround(kMax);
	Check(low.first == 1 && low.last == 3 && !low.previous, "lower edge");
	Check(high.first == kMax - 2 && high.last == kMax && !high.next, "upper edge");
	Check(!FeedPageAround(0).first && !FeedPageAround(kMax, 1).first, "outside range");
	Check(FeedPageAround(4, -1).last == 1, "partial first page");
	Check(FeedPageAround(kMax - 3, 1).first == kMax, "partial last page");
	Check(FeedPageAround(23, 1).first == FeedPageAround(23).last + 1,
		"consecutive pages");
	auto source = FeedSource();
	source.unread.count = 6;
	Check(!source.group && source.counts(std::nullopt).displayed() == 6,
		"legacy channel");
	Check(source.tracksUnread(false) && !source.tracksUnread(true),
		"preview leaves channel progress unchanged");
	source.group = true;
	Check(!source.tracksUnread(false) && !source.counts(std::nullopt).displayed()
		&& !source.counts(9).displayed()
		&& !source.counts(9).markable(), "group isolation");
}

void Unread() {
	auto local = FeedUnread();
	Check(!local.record(1, 10, { 9, 10 }), "missing baseline");
	local.baseline = 10;
	Check(local.record(8, 15, { 8, 10, 11, 15, 11 }), "new posts");
	Check(local.count == 2, "skip gaps and duplicate IDs");
	Check(!local.record(11, 15, { 15, 11 }), "overlapping page");
	Check(local.record(11, 16, { 16, 15, 14, 13, 12, 11 }), "fill gaps");
	Check(local.count == 6 && local.covered.size() == 1, "compact ranges");
	const auto unjoined = FeedCount{ .local = local.count };
	auto joined = FeedCount{ .local = 17, .joined = 4 };
	Check(unjoined.displayed() + joined.displayed() == 10, "mixed total");
	Check(!unjoined.markable() && joined.markable(), "joined targets only");
	joined.joined = 0;
	Check(!joined.markable() && joined.displayed() == 0, "native zero");
	Check(unjoined.displayed() == 6, "local count retained after read");
	joined.joined.reset();
	Check(!joined.markable(), "left before confirmation");
}

void Paging() {
	auto window = FeedWindow();
	Check(window.preload(Data::MaxMessagePosition, 24, 24, true, false)
		== FeedDirection::Older, "initial page");
	for (auto i = 2000; i != 0; --i) {
		const auto removed = window.insert(Post(i, i % 100 + 1), false);
		Check(window.posts().size() <= FeedWindow::kLimit, "bounded window");
		if (!removed.empty()) {
			Check(removed.front().msg == i + FeedWindow::kLimit, "evict latest");
			Check(FeedOffset::ResumeAt(removed.front().msg, true).requestId(true)
				== removed.front().msg.bare, "resume newer");
		}
	}
	const auto page = window.slice(Data::MaxMessagePosition, 240, 0, false, true);
	Check(page.ids.size() == FeedWindow::kLimit && page.skippedBefore == 0
		&& !page.skippedAfter && !page.fullCount, "reversible tail");
	Check(window.preload(window.posts().back().position, 24, 24, false, true)
		== FeedDirection::Newer, "downward page");
	for (auto i = FeedWindow::kLimit + 1; i <= 2000; ++i) {
		const auto removed = window.insert(Post(i, i % 100 + 1), true);
		Check(removed.size() == 1 && removed.front().msg == i - FeedWindow::kLimit,
			"evict oldest");
		Check(FeedOffset::ResumeAt(removed.front().msg, false).requestId(false)
			== removed.front().msg.bare + 1, "resume older");
	}
	Check(window.posts().back().position.fullId.msg == 2000, "return to latest");
	const auto anchor = Post(1900, 1).position;
	const auto around = window.slice(anchor, 3, 4, true, false);
	Check(around.ids.size() == 8 && around.ids[3] == anchor.fullId,
		"restore exact position");
	Check(FeedOffset::Around(anchor, Channel(1), false).requestId(false) == 1901,
		"include anchor in older page");
	Check(FeedOffset::Around(anchor, Channel(1), true).requestId(true) == 1901,
		"exclude anchor from newer page");
	Check(FeedOffset::Around(anchor, Channel(2), false).date == anchor.date,
		"same-second peer boundary");
	Check(window.remove(anchor.fullId) && !window.remove(anchor.fullId),
		"delete only once");
	window = FeedWindow();
	Check(window.posts().empty() && !window.contains(page.ids.front()),
		"drop window on stop");
	Check(window.preload(Data::MaxMessagePosition, 24, 24, false, false)
		== FeedDirection::None, "do not spin on a disconnected source");
}

void Albums() {
	auto window = FeedWindow();
	for (auto i = 1; i <= FeedWindow::kLimit; ++i) {
		Check(window.insert(Post(i, 1, i <= 10 ? 12 : 0), true).empty(),
			"fill window");
	}
	Check(window.insert(Post(5), false).empty()
		&& window.posts().size() == FeedWindow::kLimit, "duplicate message");
	const auto slice = window.slice(Post(6).position, 1, 1, false, false);
	Check(slice.ids.size() == 10 && slice.skippedBefore == 0,
		"expand both album edges");
	const auto removed = window.insert(Post(241), true);
	Check(removed.size() == 10 && window.posts().front().position.fullId.msg == 11,
		"evict a whole album");
	auto tied = FeedWindow();
	Check(tied.insert(Post(1, 2, 12), true).empty(), "first tied post");
	Check(tied.insert(Post(1, 1, 12), true).empty(), "second tied post");
	const auto one = tied.slice(Post(1, 1).position, 0, 0, false, false);
	Check(one.ids.size() == 1 && one.ids.front().peer == Channel(1),
		"separate albums across channels");
}

}

int main() {
	Addresses();
	Preview();
	Unread();
	Paging();
	Albums();
	return 0;
}
