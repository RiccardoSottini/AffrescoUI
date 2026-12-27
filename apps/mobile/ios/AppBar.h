#pragma once

/// @file
/// The bar over an open app on iOS: the way back to the player, which iOS has no button of its own for.

#import <UIKit/UIKit.h>

/// A window behind AffrescoUI's that holds a navigation bar at the top, and gives AffrescoUI's what is left below it.
/// The app draws and is touched only there, so nothing of it can cover the way back.
@interface AppBar : NSObject

/// Told when the way back is pressed.
@property(nonatomic, copy) void (^back)(void);
/// Told when the other button is pressed.
@property(nonatomic, copy) void (^act)(void);

/// Shows the bar over a window, in place of what it said.
/// @param window AffrescoUI's window.
/// @param back The way back's label.
/// @param title What is open.
/// @param action The other button's label, or nil for none.
- (void)showOver:(UIWindow*)window back:(NSString*)back title:(NSString*)title action:(NSString*)action;
/// Takes the bar away: the window it was over has the whole screen again.
- (void)hide;

@end
