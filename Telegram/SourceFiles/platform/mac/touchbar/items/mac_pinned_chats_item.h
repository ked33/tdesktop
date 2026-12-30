#pragma once

#include <AppKit/NSImageView.h>

#include "platform/mac/touchbar/mac_touchbar_host.h"

API_AVAILABLE(macos(10.12.2))
@interface PinnedDialogsPanel : NSImageView
- (id)init:(rpl::producer<TouchBar::PinnedSnapshot>)pinned
		commands:(TouchBar::HostCommands)commands
		destroyEvent:(rpl::producer<>)destroyEvent;
@end
