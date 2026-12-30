#pragma once

namespace Main {
class Session;
} // namespace Main

namespace Ui {

void ScheduleThanosEffectWarmUp(
	not_null<Main::Session*> session,
	rpl::lifetime &lifetime);

} // namespace Ui
