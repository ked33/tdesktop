#include "menu/menu_item_rate_transcribe_session.h"

#include "api/api_transcribes.h"
#include "apiwrap.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"

namespace Menu {

Fn<void(bool)> RateTranscribeCallbackFactory(
		not_null<HistoryItem*> item) {
	const auto owner = &item->history()->owner();
	const auto itemId = item->fullId();
	return [=](bool good) {
		if (const auto item = owner->message(itemId)) {
			owner->session().api().transcribes().rate(item, good);
		}
	};
}

bool HasRateTranscribeItem(not_null<HistoryItem*> item) {
	const auto &transcribes = item->history()->session().api().transcribes();
	const auto &entry = transcribes.entry(item);
	return entry.transcriptionId
		&& !entry.result.isEmpty()
		&& !transcribes.isRated(item);
}

} // namespace Menu
