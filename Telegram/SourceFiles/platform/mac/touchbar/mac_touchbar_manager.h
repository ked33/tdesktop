#pragma once

#import <AppKit/NSTouchBar.h>

#include "platform/mac/touchbar/mac_touchbar_host.h"

API_AVAILABLE(macos(10.12.2))
@interface RootTouchBar : NSTouchBar<NSTouchBarDelegate>
- (id)initWithHost:(TouchBar::RootHost)host;
- (void)invalidate;
@end
