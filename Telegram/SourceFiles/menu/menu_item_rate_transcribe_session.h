#pragma once

class HistoryItem;

namespace Menu {

[[nodiscard]] Fn<void(bool)> RateTranscribeCallbackFactory(
	not_null<HistoryItem*>);

[[nodiscard]] bool HasRateTranscribeItem(not_null<HistoryItem*>);

} // namespace Menu
