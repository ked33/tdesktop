#pragma once

#include "platform/mac/touchbar/mac_touchbar_host.h"

#import <AppKit/NSScrubberItemView.h>

@interface PickerImageItemView : NSScrubberImageItemView
@end

@interface PickerScrubberItemView : PickerImageItemView {
	@public
	uint64_t documentId;
}
- (void)setPlaying:(BOOL)playing;
- (void)showDocumentId:(uint64_t)stickerId
	commands:(TouchBar::HostCommands)commands
	cache:(NSCache*)cache;
@end // @interface PickerScrubberItemView
