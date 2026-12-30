#pragma once

#import <AppKit/NSTouchBar.h>

#include "platform/mac/touchbar/mac_touchbar_host.h"

namespace TouchBar::Main {

const auto kPinnedPanelItemIdentifier = @"pinnedPanel";
const auto kPopoverInputItemIdentifier = @"popoverInput";
const auto kPopoverPickerItemIdentifier = @"pickerButtons";

} // namespace TouchBar::Main

API_AVAILABLE(macos(10.12.2))
@interface TouchBarMain : NSTouchBar
- (id)init:(TouchBar::RootHost)host
	touchBarSwitches:(rpl::producer<>)touchBarSwitches;
@end
