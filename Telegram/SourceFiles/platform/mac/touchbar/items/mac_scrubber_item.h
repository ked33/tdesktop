#pragma once

#include "platform/mac/touchbar/mac_touchbar_host.h"

#import <AppKit/NSPopoverTouchBarItem.h>
#import <AppKit/NSTouchBar.h>

API_AVAILABLE(macos(10.12.2))
@interface StickerEmojiPopover : NSPopoverTouchBarItem<NSTouchBarDelegate>
- (id)init:(TouchBar::RootHost)host
		identifier:(NSTouchBarItemIdentifier)identifier
		destroyEvent:(rpl::producer<>)destroyEvent;
@end
