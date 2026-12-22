/// @file
/// The desktop helpers on macOS (Cocoa, ARC): the colour scheme from the user's defaults, the Dock icon, the Spaces
/// a window kept on top joins, and the menu bar at the top of the screen. The bar belongs to the app, so each window
/// keeps its menus and shows them when it gets the focus. Items carry no key equivalents: the window's key handling
/// runs shortcuts, so a shortcut never runs twice.

#include "platform/Desktop.hpp"

#include "affresco/render/Bitmap.hpp"
#include "affresco/render/Window.hpp"

#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_COCOA
#include <GLFW/glfw3native.h>

#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>

#include <cstddef>
#include <cstring>
#include <utility>

/// The target of a window's menu items: an item's tag is its index in the actions.
@interface AffrescoMenuTarget : NSObject {
@public
	std::vector<std::function<void()>> actions;     ///< What each item does.
	affresco::platform::desktop::MenuChosen chosen; ///< Runs it.
}
/// Runs a chosen item.
/// @param item The item.
- (void)choose:(NSMenuItem*)item;
@end

@implementation AffrescoMenuTarget
- (void)choose:(NSMenuItem*)item {
	const auto index = static_cast<std::size_t>(item.tag);
	if(index < actions.size() && chosen) chosen(actions[index]); // a copy: running it may replace the menus
}
@end

namespace affresco::platform::desktop {

namespace {

/// NSString from UTF-8.
/// @param text The text.
/// @return It.
NSString* string(const std::string& text) { return [NSString stringWithUTF8String:text.c_str()] ?: @""; }

/// The app's own menu (Hide, Quit...), first in every bar as on every Mac app.
/// @return The menu's item.
NSMenuItem* applicationMenu() {
	NSString* name = NSRunningApplication.currentApplication.localizedName ?: @"";
	NSMenu* menu = [[NSMenu alloc] initWithTitle:name];
	[menu addItemWithTitle:[@"About " stringByAppendingString:name]
	                action:@selector(orderFrontStandardAboutPanel:)
	         keyEquivalent:@""];
	[menu addItem:NSMenuItem.separatorItem];
	[menu addItemWithTitle:[@"Hide " stringByAppendingString:name] action:@selector(hide:) keyEquivalent:@"h"];
	NSMenuItem* others = [menu addItemWithTitle:@"Hide Others"
	                                     action:@selector(hideOtherApplications:)
	                              keyEquivalent:@"h"];
	others.keyEquivalentModifierMask = NSEventModifierFlagOption | NSEventModifierFlagCommand;
	[menu addItemWithTitle:@"Show All" action:@selector(unhideAllApplications:) keyEquivalent:@""];
	[menu addItem:NSMenuItem.separatorItem];
	[menu addItemWithTitle:[@"Quit " stringByAppendingString:name] action:@selector(terminate:) keyEquivalent:@"q"];

	NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:name action:nil keyEquivalent:@""];
	item.submenu = menu;
	return item;
}

/// A menu bar on macOS.
class MacMenuBar final : public MenuBar {
public:
	/// An empty bar.
	/// @param window The GLFW window.
	/// @param chosen Runs chosen items.
	MacMenuBar(GLFWwindow* window, MenuChosen chosen)
	    : window_(window), target_([[AffrescoMenuTarget alloc] init]), original_(NSApp.mainMenu) {
		target_->chosen = std::move(chosen);
	}

	/// Gives the app back GLFW's menu if this bar is shown.
	~MacMenuBar() override {
		target_->chosen = nullptr;
		target_->actions.clear();
		if(menu_ && NSApp.mainMenu == menu_) NSApp.mainMenu = original_;
	}

	MacMenuBar(const MacMenuBar&) = delete;
	MacMenuBar& operator=(const MacMenuBar&) = delete;
	MacMenuBar(MacMenuBar&&) = delete;
	MacMenuBar& operator=(MacMenuBar&&) = delete;

	void show(const std::vector<MenuItem>& menus) override {
		const bool shown = menu_ && NSApp.mainMenu == menu_;
		target_->actions.clear();
		menu_ = nil;
		if(!menus.empty()) {
			menu_ = [[NSMenu alloc] initWithTitle:@""];
			[menu_ addItem:applicationMenu()];
			for(const MenuItem& item : menus) [menu_ addItem:build(item)];
		}
		if(shown || glfwGetWindowAttrib(window_, GLFW_FOCUSED) == GLFW_TRUE) activate();
	}

	void activate() override { NSApp.mainMenu = menu_ ? menu_ : original_; }

private:
	/// Builds an item, and its submenu.
	/// @param item The item.
	/// @return It.
	NSMenuItem* build(const MenuItem& item) {
		if(item.separator) return NSMenuItem.separatorItem;
		NSMenuItem* native = [[NSMenuItem alloc] initWithTitle:string(item.title) action:nil keyEquivalent:@""];
		native.enabled = item.enabled;
		if(!item.submenu.empty()) {
			NSMenu* submenu = [[NSMenu alloc] initWithTitle:native.title];
			submenu.autoenablesItems = NO; // enabled as the items say
			for(const MenuItem& child : item.submenu) [submenu addItem:build(child)];
			native.submenu = submenu;
		} else if(item.run) {
			native.target = target_;
			native.action = @selector(choose:);
			native.tag = static_cast<NSInteger>(target_->actions.size());
			target_->actions.push_back(item.run);
		}
		return native;
	}

	GLFWwindow* window_;         ///< Its window.
	AffrescoMenuTarget* target_; ///< Runs the items.
	NSMenu* original_;           ///< GLFW's menu, shown when this window has none.
	NSMenu* menu_ = nil;         ///< This window's, or nil.
};

} // namespace

ColorScheme colorScheme() {
	@autoreleasepool {
		NSString* style = [NSUserDefaults.standardUserDefaults stringForKey:@"AppleInterfaceStyle"];
		return [style isEqualToString:@"Dark"] ? ColorScheme::Dark : ColorScheme::Light;
	}
}

bool reducedMotion() { return NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion; }

bool reducedTransparency() { return NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceTransparency; }

namespace {

/// The two observers of the appearance: the interface style's and the accessibility options' (motion and
/// transparency). Removed when
/// destroyed, so no notification reaches a platform that has gone.
class MacAppearanceWatch final : public AppearanceWatch {
public:
	/// Starts observing.
	/// @param changed Called on the main queue after each change.
	explicit MacAppearanceWatch(std::function<void()> changed) {
		void (^announce)(NSNotification*) = ^(NSNotification*) {
		  changed();
		};
		theme_ =
		    [NSDistributedNotificationCenter.defaultCenter addObserverForName:@"AppleInterfaceThemeChangedNotification"
		                                                               object:nil
		                                                                queue:NSOperationQueue.mainQueue
		                                                           usingBlock:announce];
		motion_ = [NSWorkspace.sharedWorkspace.notificationCenter
		    addObserverForName:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification
		                object:nil
		                 queue:NSOperationQueue.mainQueue
		            usingBlock:announce];
	}
	/// Stops observing.
	~MacAppearanceWatch() override {
		[NSDistributedNotificationCenter.defaultCenter removeObserver:theme_];
		[NSWorkspace.sharedWorkspace.notificationCenter removeObserver:motion_];
	}
	MacAppearanceWatch(const MacAppearanceWatch&) = delete;
	MacAppearanceWatch& operator=(const MacAppearanceWatch&) = delete;
	MacAppearanceWatch(MacAppearanceWatch&&) = delete;
	MacAppearanceWatch& operator=(MacAppearanceWatch&&) = delete;

private:
	id theme_;  ///< The interface style's observer.
	id motion_; ///< The accessibility display options' observer: reduced motion and reduced transparency.
};

} // namespace

std::unique_ptr<AppearanceWatch> watchColorScheme(std::function<void()> changed) {
	return std::make_unique<MacAppearanceWatch>(std::move(changed));
}

void keepOutOfSwitcher() { [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory]; }

// Every Space, but not a full-screen app's: that takes FullScreenAuxiliary, which this never sets (and clears)
void showOnEveryDesktop(GLFWwindow* window, bool every) {
	NSWindow* native = glfwGetCocoaWindow(window);
	if(!native) return;
	NSWindowCollectionBehavior behavior = native.collectionBehavior;
	behavior &= ~NSWindowCollectionBehaviorFullScreenAuxiliary;
	if(every)
		behavior =
		    (behavior & ~NSWindowCollectionBehaviorMoveToActiveSpace) | NSWindowCollectionBehaviorCanJoinAllSpaces;
	else behavior &= ~NSWindowCollectionBehaviorCanJoinAllSpaces;
	native.collectionBehavior = behavior;
}

namespace {

/// What watchReopen() calls, or an empty function.
/// @return It.
std::function<void()>& reopenedCallback() {
	static std::function<void()> callback;
	return callback;
}

} // namespace

void watchReopen(std::function<void()> reopened) {
	reopenedCallback() = std::move(reopened);
	static bool added = false; // GLFW's application delegate has no reopen of its own: it gets this one, once
	if(added || NSApp.delegate == nil) return;
	added = true;
	const SEL selector = @selector(applicationShouldHandleReopen:hasVisibleWindows:);
	const objc_method_description method =
	    protocol_getMethodDescription(@protocol(NSApplicationDelegate), selector, NO, YES);
	BOOL (^reopen)(id, NSApplication*, BOOL) = ^BOOL(id, NSApplication*, BOOL) {
	  if(reopenedCallback()) reopenedCallback()();
	  return YES; // and AppKit does what it does by default
	};
	class_addMethod([NSApp.delegate class], selector, imp_implementationWithBlock(reopen), method.types);
}

void setApplicationIcon(const Bitmap* icon) {
	@autoreleasepool {
		if(!icon) {
			NSApp.applicationIconImage = nil; // the bundle's icon again
			return;
		}
		// Cocoa's default bitmap format is the Bitmap's: premultiplied RGBA, 8 bits a channel, top row first
		NSBitmapImageRep* rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
		                                                                pixelsWide:icon->width()
		                                                                pixelsHigh:icon->height()
		                                                             bitsPerSample:8
		                                                           samplesPerPixel:4
		                                                                  hasAlpha:YES
		                                                                  isPlanar:NO
		                                                            colorSpaceName:NSDeviceRGBColorSpace
		                                                               bytesPerRow:icon->width() * 4
		                                                              bitsPerPixel:32];
		if(!rep) return;
		std::memcpy(rep.bitmapData, icon->pixels().data(), icon->pixels().size());
		NSBitmapImageRep* srgb = [rep bitmapImageRepByRetaggingWithColorSpace:NSColorSpace.sRGBColorSpace] ?: rep;
		NSImage* image = [[NSImage alloc] initWithSize:NSMakeSize(icon->width(), icon->height())];
		[image addRepresentation:srgb];
		NSApp.applicationIconImage = image;
	}
}

std::vector<std::uint8_t> clipboardImagePng(std::size_t most) {
	@autoreleasepool {
		NSPasteboard* board = NSPasteboard.generalPasteboard;
		NSData* data = [board dataForType:NSPasteboardTypePNG];
		if(!data) { // a TIFF (what most apps copy) becomes a PNG, which the image decoder reads
			NSData* tiff = [board dataForType:NSPasteboardTypeTIFF];
			if(!tiff || tiff.length > most) return {};
			NSBitmapImageRep* rep = [NSBitmapImageRep imageRepWithData:tiff];
			data = rep ? [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] : nil;
		}
		if(!data || data.length == 0 || data.length > most) return {};
		const auto* bytes = static_cast<const std::uint8_t*>(data.bytes);
		return {bytes, bytes + data.length};
	}
}

bool setClipboardImage(const Bitmap& image) {
	@autoreleasepool {
		// As the Dock icon: the Bitmap's pixels are Cocoa's default format, premultiplied RGBA, top row first
		NSBitmapImageRep* rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
		                                                                pixelsWide:image.width()
		                                                                pixelsHigh:image.height()
		                                                             bitsPerSample:8
		                                                           samplesPerPixel:4
		                                                                  hasAlpha:YES
		                                                                  isPlanar:NO
		                                                            colorSpaceName:NSDeviceRGBColorSpace
		                                                               bytesPerRow:image.width() * 4
		                                                              bitsPerPixel:32];
		if(!rep) return false;
		std::memcpy(rep.bitmapData, image.pixels().data(), image.pixels().size());
		NSBitmapImageRep* srgb = [rep bitmapImageRepByRetaggingWithColorSpace:NSColorSpace.sRGBColorSpace] ?: rep;
		NSData* png = [srgb representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
		NSData* tiff = srgb.TIFFRepresentation;
		if(!png) return false;
		NSPasteboard* board = NSPasteboard.generalPasteboard;
		[board clearContents];
		[board setData:png forType:NSPasteboardTypePNG];
		if(tiff) [board setData:tiff forType:NSPasteboardTypeTIFF];
		return true;
	}
}

std::unique_ptr<MenuBar> createMenuBar(GLFWwindow* window, MenuChosen chosen) {
	return std::make_unique<MacMenuBar>(window, std::move(chosen));
}

} // namespace affresco::platform::desktop
