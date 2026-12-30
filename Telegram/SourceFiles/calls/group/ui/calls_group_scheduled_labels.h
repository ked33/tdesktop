#pragma once

#include "base/object_ptr.h"

namespace Ui {
class RpWidget;
} // namespace Ui

namespace Calls::Group::Ui {

using namespace ::Ui;

[[nodiscard]] rpl::producer<QString> StartsWhenText(
	rpl::producer<TimeId> date);

[[nodiscard]] object_ptr<RpWidget> CreateGradientLabel(
	QWidget *parent,
	rpl::producer<QString> text);

} // namespace Calls::Group::Ui
