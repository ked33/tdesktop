#pragma once

class DocumentData;
class HistoryItem;

namespace Media::Streaming::Mpv {

enum class OpenResult {
	Success,
	Unsupported,
	PlayerNotFound,
	Failed,
};

[[nodiscard]] bool CanOpenVideoMessageInMpv(
	HistoryItem *item,
	DocumentData *document);
[[nodiscard]] OpenResult OpenVideoMessageInMpv(
	HistoryItem *item,
	DocumentData *document);

} // namespace Media::Streaming::Mpv
