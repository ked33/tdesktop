#pragma once

#include "base/basic_types.h"

namespace Ui::Menu {
class ItemBase;
} // namespace Ui::Menu

namespace Ui {
class InputField;
class PopupMenu;
} // namespace Ui

namespace Menu {

void InsertTextAtCursor(
	not_null<Ui::InputField*> field,
	const QString &text);

not_null<Ui::Menu::ItemBase*> AddTimecodeAction(
	not_null<Ui::PopupMenu*> menu,
	const QString &timecode,
	rpl::producer<QString> updates,
	Fn<void()> callback);

} // namespace Menu
