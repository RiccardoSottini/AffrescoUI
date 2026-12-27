#pragma once

/// @file
/// The camera that reads a code on the computer's screen, over the player until one is read or the person closes it.

#import <UIKit/UIKit.h>

/// Shows the camera and reads QR codes. The person has let the player use the camera before it is presented. Nothing it
/// sees is kept.
@interface CodeScanner : UIViewController

/// What to point it at.
@property(nonatomic, copy) NSString* hint;
/// The label of the button that closes it.
@property(nonatomic, copy) NSString* cancel;
/// Whether a text read is the code looked for; the camera goes on past any other.
@property(nonatomic, copy) BOOL (^accepts)(NSString* text);
/// Told once, after it closes: the text, or nil when the person closed it.
@property(nonatomic, copy) void (^ended)(NSString* text);

@end
