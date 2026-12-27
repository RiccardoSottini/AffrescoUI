/// @file
/// player::Phone on iOS: the bundle's files, Application Support, the Keychain, the camera and the bar.

#include "../src/Phone.hpp"

#import "AppBar.h"
#import "CodeScanner.h"

#include <affresco/core/Log.hpp>

#import <AVFoundation/AVFoundation.h>
#import <Security/Security.h>
#import <UIKit/UIKit.h>

#include <stdexcept>
#include <string>
#include <utility>

namespace player {

namespace {

/// A text as Foundation has it.
/// @param text UTF-8.
/// @return It.
NSString* textOf(const std::string& text) { return [NSString stringWithUTF8String:text.c_str()] ?: @""; }

/// The Keychain's item that keeps the secret.
/// @return What finds it.
NSMutableDictionary* secretItem() {
	return [@{
		(__bridge id)kSecClass : (__bridge id)kSecClassGenericPassword,
		(__bridge id)kSecAttrService : NSBundle.mainBundle.bundleIdentifier ?: @"affrescoui",
		(__bridge id)kSecAttrAccount : @"joined-computer"
	} mutableCopy];
}

/// AffrescoUI's window: SDL's, the one that takes the keyboard.
/// @return It, or nil before it opens.
UIWindow* appWindow() {
	for(UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
		if(![scene isKindOfClass:UIWindowScene.class]) continue;
		for(UIWindow* window in static_cast<UIWindowScene*>(scene).windows)
			if([NSStringFromClass(window.rootViewController.class) hasPrefix:@"SDL"] && !window.hidden) return window;
	}
	return nil;
}

/// An iPhone or an iPad. UIKit calls everything on the main thread, where SDL runs the program too: in one callback
/// that ends with the program, so each function here releases what it used itself.
class IosPhone final : public Phone {
public:
	/// Finds the folders.
	/// @throws std::runtime_error If the apps' data folder can't be made.
	IosPhone() : bar_([[AppBar alloc] init]) {
		NSURL* support = [NSFileManager.defaultManager URLForDirectory:NSApplicationSupportDirectory
		                                                      inDomain:NSUserDomainMask
		                                             appropriateForURL:nil
		                                                        create:YES
		                                                         error:nil];
		if(!support) throw std::runtime_error("there is no folder for the apps' data");
		data_ = std::filesystem::path(support.fileSystemRepresentation) / "apps";
		assets_ = std::filesystem::path(NSBundle.mainBundle.resourcePath.fileSystemRepresentation) / "examples";
		bar_.back = ^{
			if(onBack) onBack();
		};
		bar_.act = ^{
			if(onAction) onAction();
		};
	}

	[[nodiscard]] std::filesystem::path assets() const override { return assets_; }
	[[nodiscard]] std::filesystem::path data() const override { return data_; }

	[[nodiscard]] bool canScan() const override {
		@autoreleasepool {
			return [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo] != nil;
		}
	}

	void scan(ScanWords words, std::function<bool(const std::string& text)> accepts,
	          std::function<void(Scan what, std::string text)> ended) override {
		@autoreleasepool {
			if(!canScan()) return ended(Scan::Missing, {});
			[AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo
			                         completionHandler:^(BOOL granted) {
				                         dispatch_async(dispatch_get_main_queue(), ^{
					                         if(granted) present(words, accepts, ended);
					                         else ended(Scan::Refused, {});
				                         });
			                         }];
		}
	}

	[[nodiscard]] std::string readSecret() const override {
		@autoreleasepool {
			NSMutableDictionary* query = secretItem();
			query[(__bridge id)kSecReturnData] = @YES;
			CFTypeRef found = nullptr;
			if(SecItemCopyMatching((__bridge CFDictionaryRef)query, &found) != errSecSuccess) return {};
			NSData* data = CFBridgingRelease(found);
			return {static_cast<const char*>(data.bytes), data.length};
		}
	}

	bool keepSecret(const std::string& text) override {
		@autoreleasepool {
			NSDictionary* value = @{
				(__bridge id)kSecValueData : [NSData dataWithBytes:text.data() length:text.size()],
				// Never in a backup nor on another device, and only while the phone is unlocked
				(__bridge id)kSecAttrAccessible : (__bridge id)kSecAttrAccessibleWhenUnlockedThisDeviceOnly
			};
			NSMutableDictionary* item = secretItem();
			OSStatus status = SecItemUpdate((__bridge CFDictionaryRef)item, (__bridge CFDictionaryRef)value);
			if(status == errSecItemNotFound) {
				[item addEntriesFromDictionary:value];
				status = SecItemAdd((__bridge CFDictionaryRef)item, nullptr);
			}
			if(status != errSecSuccess)
				affresco::log(affresco::LogLevel::Warning, "player: the Keychain answered " + std::to_string(status));
			return status == errSecSuccess;
		}
	}

	void forgetSecret() override {
		@autoreleasepool {
			SecItemDelete((__bridge CFDictionaryRef)secretItem());
		}
	}

	void showBar(const std::optional<Bar>& bar) override {
		@autoreleasepool {
			UIWindow* const window = appWindow();
			if(!bar || !window) return [bar_ hide];
			[bar_ showOver:window
			          back:textOf(bar->back)
			         title:textOf(bar->title)
			        action:bar->action.empty() ? nil : textOf(bar->action)];
		}
	}

private:
	/// Shows the camera over AffrescoUI's window.
	/// @param words What it says.
	/// @param accepts See scan().
	/// @param ended See scan().
	static void present(const ScanWords& words, const std::function<bool(const std::string&)>& accepts,
	                    const std::function<void(Scan, std::string)>& ended) {
		UIViewController* const over = appWindow().rootViewController;
		if(!over) return ended(Scan::Cancelled, {});
		CodeScanner* scanner = [[CodeScanner alloc] init];
		scanner.hint = textOf(words.hint);
		scanner.cancel = textOf(words.cancel);
		scanner.modalPresentationStyle = UIModalPresentationFullScreen;
		scanner.accepts = ^BOOL(NSString* text) {
			return accepts(text.UTF8String);
		};
		scanner.ended = ^(NSString* text) {
			if(text) ended(Scan::Read, text.UTF8String);
			else ended(Scan::Cancelled, {});
		};
		[over presentViewController:scanner animated:YES completion:nil];
	}

	AppBar* bar_;                  ///< The bar over an open app.
	std::filesystem::path assets_; ///< See assets().
	std::filesystem::path data_;   ///< See data().
};

} // namespace

std::unique_ptr<Phone> createPhone(affresco::Executor& /*executor*/) { return std::make_unique<IosPhone>(); }

} // namespace player
