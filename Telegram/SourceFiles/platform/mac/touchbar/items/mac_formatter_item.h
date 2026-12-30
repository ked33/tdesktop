#pragma once

#include "platform/mac/touchbar/mac_touchbar_host.h"

#import <AppKit/NSPopoverTouchBarItem.h>
#import <AppKit/NSTouchBar.h>

API_AVAILABLE(macos(10.12.2))
@interface TextFormatPopover : NSPopoverTouchBarItem
- (id)init:(NSTouchBarItemIdentifier)identifier
	applyFormat:(Fn<void(TouchBar::FormatKind)>)applyFormat;
@end
