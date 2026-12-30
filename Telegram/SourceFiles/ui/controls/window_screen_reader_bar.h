#pragma once

#include "base/object_ptr.h"

namespace Ui {
class RpWidget;

[[nodiscard]] object_ptr<RpWidget> CreateScreenReaderBar(
	not_null<QWidget*> parent,
	Fn<void()> disableCallback);

} // namespace Ui
