/// @file
/// AppBar: UIKit's navigation bar in a window of its own.

#import "AppBar.h"

/// The controller of the bar's window: the bar under the status bar, and the app's window below it.
@interface AppBarController : UIViewController <UINavigationBarDelegate>
/// AffrescoUI's window, placed below the bar.
@property(nonatomic, weak) UIWindow* app;
/// The bar.
@property(nonatomic, readonly) UINavigationBar* bar;
@end

@implementation AppBarController

- (instancetype)init {
	if((self = [super initWithNibName:nil bundle:nil])) _bar = [[UINavigationBar alloc] init];
	return self;
}

- (void)viewDidLoad {
	[super viewDidLoad];
	self.view.backgroundColor = UIColor.systemBackgroundColor;
	self.bar.delegate = self;
	self.bar.translatesAutoresizingMaskIntoConstraints = NO;
	[self.view addSubview:self.bar];
	UILayoutGuide* safe = self.view.safeAreaLayoutGuide;
	[NSLayoutConstraint activateConstraints:@[
		[self.bar.topAnchor constraintEqualToAnchor:safe.topAnchor],
		[self.bar.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor],
		[self.bar.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor]
	]];
}

- (void)viewDidLayoutSubviews {
	[super viewDidLayoutSubviews];
	[self.bar layoutIfNeeded];
	CGRect below = self.view.window.frame;
	const CGFloat top = CGRectGetMaxY(self.bar.frame);
	below.origin.y += top;
	below.size.height -= top;
	if(self.app && below.size.height > 0.0 && !CGRectEqualToRect(self.app.frame, below)) self.app.frame = below;
}

- (UIBarPosition)positionForBar:(id<UIBarPositioning>)bar {
	return UIBarPositionTopAttached; // its colour goes on under the status bar
}

@end

@implementation AppBar {
	UIWindow* window_;             ///< The bar's window, while it shows.
	AppBarController* controller_; ///< Its controller.
}

- (void)showOver:(UIWindow*)window back:(NSString*)back title:(NSString*)title action:(NSString*)action {
	if(!window_) {
		window_ = [[UIWindow alloc] initWithWindowScene:window.windowScene];
		controller_ = [[AppBarController alloc] init];
		window_.windowLevel = window.windowLevel - 1.0;
		window_.rootViewController = controller_;
		window_.hidden = NO; // shown, but the app's window stays the one with the keyboard
	}
	controller_.app = window;
	UINavigationItem* item = [[UINavigationItem alloc] initWithTitle:title];
	__weak AppBar* weakSelf = self;
	UIAction* leave = [UIAction actionWithTitle:back
	                                      image:[UIImage systemImageNamed:@"chevron.backward"]
	                                 identifier:nil
	                                    handler:^(__kindof UIAction*) {
		                                    if(weakSelf.back) weakSelf.back();
	                                    }];
	UIButtonConfiguration* look = [UIButtonConfiguration plainButtonConfiguration];
	look.imagePadding = 4.0;
	look.baseForegroundColor = UIColor.labelColor;
	look.contentInsets = NSDirectionalEdgeInsetsMake(8.0, 4.0, 8.0, 8.0);
	item.leftBarButtonItem =
	    [[UIBarButtonItem alloc] initWithCustomView:[UIButton buttonWithConfiguration:look primaryAction:leave]];
	if(action) {
		UIAction* act = [UIAction actionWithTitle:action
		                                    image:nil
		                               identifier:nil
		                                  handler:^(__kindof UIAction*) {
			                                  if(weakSelf.act) weakSelf.act();
		                                  }];
		item.rightBarButtonItem = [[UIBarButtonItem alloc] initWithPrimaryAction:act];
	}
	[controller_.bar setItems:@[ item ] animated:NO];
	[controller_.view setNeedsLayout];
}

- (void)hide {
	if(!window_) return;
	UIWindow* const app = controller_.app;
	app.frame = window_.frame;
	window_.hidden = YES;
	window_.rootViewController = nil;
	window_ = nil;
	controller_ = nil;
}

@end
