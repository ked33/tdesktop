#pragma once

#include <rpl/producer.h>

namespace style {
struct SideBarButton;
} // namespace style

namespace Ui {
class RpWidget;
} // namespace Ui

namespace Main {
class Session;
} // namespace Main

namespace Dialogs {

class InnerWidget;

void SetupLoadingSkeleton(
	not_null<Ui::RpWidget*> parent,
	not_null<InnerWidget*> inner,
	not_null<Main::Session*> session,
	rpl::producer<> dismiss);

void SetupFiltersLoadingSkeleton(
	not_null<Ui::RpWidget*> parent,
	not_null<Main::Session*> session,
	const style::SideBarButton &button,
	rpl::producer<QRect> geometry);

} // namespace Dialogs
