/// @file
/// platform::sdl::system on iOS: accessibility settings, the safe area with the keyboard's frame, what an input method
/// composes, and a sleep in the main run loop, where SDL would look for events a thousand times a second. What calls
/// UIKit has an autorelease pool of its own: SDL runs the whole program in one timer's callback, whose pool never ends.

#include "platform/sdl/SdlSystem.hpp"

#include <SDL3/SDL_properties.h>

#import <CoreFoundation/CoreFoundation.h>
#import <UIKit/UIKit.h>

#include <algorithm>
#include <utility>

/// Hears the system's notifications for a Watch.
@interface AffrescoSystemObserver : NSObject {
@public
	affresco::platform::sdl::system::WatchEvents events; ///< What to call.
	bool composing;                                      ///< Something was being composed.
}
@end

namespace {

/// Where the keyboard shows, on the screen; empty while it doesn't.
CGRect keyboardFrame = CGRectZero;

} // namespace

@implementation AffrescoSystemObserver

/// An accessibility setting changed.
/// @param notification The system's.
- (void)appearanceChanged:(NSNotification*)notification {
	static_cast<void>(notification);
	events.appearance();
}

/// The keyboard comes, goes, moves or grows.
/// @param notification The system's.
- (void)keyboardMoves:(NSNotification*)notification {
	const bool hides = [notification.name isEqualToString:UIKeyboardWillHideNotification];
	keyboardFrame = hides ? CGRectZero : [notification.userInfo[UIKeyboardFrameEndUserInfoKey] CGRectValue];
	events.keyboard();
}

/// The text of SDL's hidden field changed; SDL says only what is typed for good.
/// @param notification The system's.
- (void)textChanged:(NSNotification*)notification {
	if(![notification.object isKindOfClass:UITextField.class]) return;
	UITextField* field = notification.object;
	UITextRange* marked = field.markedTextRange;
	NSString* text = marked && !field.secureTextEntry ? [field textInRange:marked] : nil;
	if(text.length == 0 && !composing) return;
	composing = text.length > 0;
	events.composing(composing ? text.UTF8String : "");
}

@end

namespace affresco::platform::sdl::system {

namespace {

/// The notifications, while it lives.
class IosWatch final : public Watch {
public:
	/// Listens.
	/// @param events What to call.
	explicit IosWatch(WatchEvents events) : observer_([[AffrescoSystemObserver alloc] init]) {
		observer_->events = std::move(events);
		listen(UIAccessibilityReduceMotionStatusDidChangeNotification, @selector(appearanceChanged:));
		listen(UIAccessibilityReduceTransparencyStatusDidChangeNotification, @selector(appearanceChanged:));
		listen(UIKeyboardWillChangeFrameNotification, @selector(keyboardMoves:));
		listen(UIKeyboardWillHideNotification, @selector(keyboardMoves:));
		listen(UITextFieldTextDidChangeNotification, @selector(textChanged:));
	}
	/// Listens no more.
	~IosWatch() override { [NSNotificationCenter.defaultCenter removeObserver:observer_]; }

	IosWatch(const IosWatch&) = delete;
	IosWatch& operator=(const IosWatch&) = delete;
	IosWatch(IosWatch&&) = delete;
	IosWatch& operator=(IosWatch&&) = delete;

private:
	/// Hears one kind of notification.
	/// @param name Its name.
	/// @param selector What it calls.
	void listen(NSNotificationName name, SEL selector) {
		[NSNotificationCenter.defaultCenter addObserver:observer_ selector:selector name:name object:nil];
	}

	AffrescoSystemObserver* observer_; ///< What the notifications call.
};

/// UIKit's window of one of SDL's.
/// @param window SDL's.
/// @return It, or nil.
UIWindow* uiWindow(SDL_Window* window) {
	return (__bridge UIWindow*)SDL_GetPointerProperty(SDL_GetWindowProperties(window),
	                                                  SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, nullptr);
}

/// What the system's bars and the keyboard cover of a window.
/// @param native The window, or nil.
/// @return How far from each edge, or std::nullopt without a window.
std::optional<SafeArea> coveredOf(UIWindow* native) {
	if(!native) return std::nullopt;
	const UIEdgeInsets insets = native.safeAreaInsets;
	CGFloat bottom = insets.bottom;
	if(!CGRectIsEmpty(keyboardFrame)) {
		const CGRect keyboard = [native convertRect:keyboardFrame fromCoordinateSpace:native.screen.coordinateSpace];
		const CGRect over = CGRectIntersection(keyboard, native.bounds);
		// One that floats over an iPad's window, or is split, covers no edge
		if(!CGRectIsNull(over) && CGRectGetMaxY(over) >= CGRectGetMaxY(native.bounds) &&
		   CGRectGetWidth(over) >= CGRectGetWidth(native.bounds) * 0.9)
			bottom = std::max(bottom, CGRectGetHeight(over));
	}
	return SafeArea{static_cast<float>(insets.top), static_cast<float>(insets.right), static_cast<float>(bottom),
	                static_cast<float>(insets.left)};
}

} // namespace

std::unique_ptr<Watch> watch(WatchEvents events) { return std::make_unique<IosWatch>(std::move(events)); }

bool reducedMotion() { return UIAccessibilityIsReduceMotionEnabled(); }

bool reducedTransparency() { return UIAccessibilityIsReduceTransparencyEnabled(); }

std::optional<SafeArea> covered(SDL_Window* window) {
	@autoreleasepool {
		return coveredOf(uiWindow(window));
	}
}

// SDL's view controller hears the keyboard until it is freed, which may be after its window: it would read freed memory
void leave(SDL_Window* window) {
	@autoreleasepool {
		UIViewController* controller = uiWindow(window).rootViewController;
		if(controller) [NSNotificationCenter.defaultCenter removeObserver:controller];
	}
}

bool forgetText() { return false; } // SDL's own text field starts again with text input

bool wait(std::optional<double> timeoutSeconds) {
	@autoreleasepool {
		CFRunLoopRunInMode(kCFRunLoopDefaultMode, timeoutSeconds.value_or(1.0e10), true);
	}
	return true;
}

// The block runs in the next run of the loop if none is under way, so a wake just before the sleep isn't lost
void wake() {
	const CFRunLoopRef loop = CFRunLoopGetMain();
	CFRunLoopPerformBlock(loop, kCFRunLoopDefaultMode, ^{
	  CFRunLoopStop(loop);
	});
	CFRunLoopWakeUp(loop);
}

} // namespace affresco::platform::sdl::system
