#pragma once

#include "base/object_ptr.h"

class UserData;

namespace Ui {
class RpWidget;
} // namespace Ui

[[nodiscard]] object_ptr<Ui::RpWidget> CreateBotIntroPreview(
	not_null<QWidget*> parent,
	not_null<UserData*> bot,
	rpl::producer<QString> text);
