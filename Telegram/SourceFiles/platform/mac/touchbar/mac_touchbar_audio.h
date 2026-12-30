#pragma once

#import <AppKit/NSTouchBar.h>

#include "platform/mac/touchbar/mac_touchbar_host.h"

API_AVAILABLE(macos(10.12.2))
@interface TouchBarAudioPlayer : NSTouchBar<NSTouchBarDelegate>
- (id)init:(rpl::producer<TouchBar::TrackSnapshot>)trackState
	commands:(TouchBar::HostCommands)commands;
- (rpl::producer<>)closeRequests;
@end
