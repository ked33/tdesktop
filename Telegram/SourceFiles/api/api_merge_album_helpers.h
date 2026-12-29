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
	uint64 videoId = 0;
	int source = -1;
	TextWithEntities text;
};

struct Batch {
	std::vector<int> media;
	std::vector<int> sources;
	TextWithEntities caption;
	std::vector<TextWithEntities> overflow;
};

[[nodiscard]] std::vector<MergeAlbumGroup> Pack(
	const std::vector<MergeAlbumKind> &kinds,
	const std::vector<uint64> &peers,
	int maxItems);

[[nodiscard]] std::vector<TextWithEntities> SplitText(
	const TextWithEntities &text,
	int limit = kMessageLimit);

[[nodiscard]] std::vector<Batch> Prepare(
	const std::vector<Item> &items,
	int maxItems,
	int captionLimit);

} // namespace AlbumMerge
} // namespace Api
