#pragma once

#include "base/basic_types.h"
#include "base/unique_qptr.h"

namespace Ui::Menu {
class ItemBase;
class Menu;
} // namespace Ui::Menu

namespace Iv {

class Delegate;

[[nodiscard]] base::unique_qptr<Ui::Menu::ItemBase> CreateZoomMenuAction(
	not_null<Ui::Menu::Menu*> menu,
	not_null<Delegate*> delegate);

} // namespace Iv
