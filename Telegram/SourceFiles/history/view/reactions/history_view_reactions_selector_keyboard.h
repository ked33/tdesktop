#pragma once

#include "history/view/reactions/history_view_reactions_selector.h"

namespace HistoryView::Reactions {

AttachSelectorResult AttachSelectorToMenu(
	not_null<Ui::PopupMenu*> menu,
	not_null<Window::SessionController*> controller,
	QPoint desiredPosition,
	not_null<HistoryItem*> item,
	Fn<void(ChosenReaction)> chosen,
	TextWithEntities about,
	std::optional<int> *collapsedTop = nullptr);

} // namespace HistoryView::Reactions
