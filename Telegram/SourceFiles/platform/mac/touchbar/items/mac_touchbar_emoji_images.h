#pragma once

#import <Foundation/NSObject.h>

@class NSImageView;

@interface TouchBarEmojiImages : NSObject
- (void)showByIndex:(int)index inView:(NSImageView*)view;
@end
