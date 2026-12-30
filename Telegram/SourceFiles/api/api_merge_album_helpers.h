/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "ui/text/text_entity.h"

namespace Api {

enum class MergeAlbumKind : uchar {
	Skip,
	PhotoVideo,
	Music,
	File,
};

struct MergeAlbumGroup {
	MergeAlbumKind kind = MergeAlbumKind::Skip;
	int from = 0;
	int till = 0;
};

[[nodiscard]] TextWithEntities DedupeMergeText(const TextWithEntities &text);
[[nodiscard]] TextWithEntities SummarizeMergeCaptions(
	const std::vector<TextWithEntities> &captions);

namespace AlbumMerge {

inline constexpr auto kMessageLimit = 4096;

struct Item {
	MergeAlbumKind kind = MergeAlbumKind::Skip;
	uint64 photoId = 0;
	uint64 documentId = 0;
	uint64 peer = 0;
	int64 message = 0;
	int source = -1;
	TextWithEntities text;
	QString link;
};

struct Part {
	int group = 0;
	std::vector<int> media;
	TextWithEntities text;
};

struct Plan {
	std::vector<Part> parts;
	std::vector<int> sources;
	int media = 0;
	int duplicates = 0;
	int skipped = 0;

	[[nodiscard]] int paidMessages() const;
};

struct Target {
	uint64 peer = 0;
	int64 topic = 0;
	uint64 sublist = 0;

	friend inline bool operator==(const Target &, const Target &) = default;
};

[[nodiscard]] bool AddTarget(std::vector<Target> &targets, Target target);

enum class Outcome {
	Pending,
	Sending,
	Sent,
	Failed,
	Unknown,
	Silent,
};

enum class Recovery {
	Refresh,
	Copy,
	Stop,
};

[[nodiscard]] Recovery Recover(
	bool expired,
	bool restricted,
	bool refreshable,
	bool refreshed,
	bool copied);

struct DeliveryProgress {
	int sent = 0;
	int failed = 0;
	int completed = 0;
	int group = 0;
	int groups = 0;
	bool sendingText = false;
};

struct Delivery {
	explicit Delivery(int count);

	[[nodiscard]] DeliveryProgress progress(const Plan &plan) const;
	[[nodiscard]] int next(const Plan &plan);
	void complete(int index, Outcome result, int temporary, int left);
	[[nodiscard]] bool retry();
	[[nodiscard]] bool ready() const;

	std::vector<Outcome> states;
	int copies = 0;
	int remaining = 0;
	bool uncertain = false;
};

[[nodiscard]] std::vector<MergeAlbumGroup> Pack(
	const std::vector<MergeAlbumKind> &kinds,
	const std::vector<uint64> &peers,
	int maxItems);

[[nodiscard]] std::vector<TextWithEntities> SplitText(
	const TextWithEntities &text,
	int limit = kMessageLimit);

[[nodiscard]] Plan Prepare(
	const std::vector<Item> &items,
	int maxItems,
	int captionLimit,
	const TextWithEntities &comment = TextWithEntities());

} // namespace AlbumMerge
} // namespace Api
