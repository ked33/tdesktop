#pragma once

#include "platform/mac/touchbar/mac_touchbar_host.h"

namespace TouchBar {

void SetupMediaViewTouchBar(
	rpl::producer<uintptr_t> winIds,
	rpl::producer<TrackSnapshot> trackState,
	rpl::producer<MediaDisplay> display,
	rpl::producer<bool> fullscreenToggled,
	MediaCommands commands,
	rpl::lifetime &lifetime);

} // namespace TouchBar
