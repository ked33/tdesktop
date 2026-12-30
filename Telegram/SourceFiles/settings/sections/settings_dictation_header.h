#pragma once

#include "base/object_ptr.h"

namespace Ui {
class RpWidget;
} // namespace Ui

namespace Settings {

[[nodiscard]] object_ptr<Ui::RpWidget> MakeDictationHeader(
	not_null<QWidget*> parent);

} // namespace Settings
