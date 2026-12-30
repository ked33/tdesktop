#pragma once

#import <AppKit/NSAccessibilityElement.h>

@protocol PinnedChatActions
- (BOOL)pressAccessiblePin:(NSAccessibilityElement*)element;
@end

@interface PinnedChatButton : NSAccessibilityElement
- (void)setUnreadCount:(int)count;
@end
