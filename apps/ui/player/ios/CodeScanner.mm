/// @file
/// CodeScanner: AVFoundation's QR reader, its picture filling the screen.

#import "CodeScanner.h"

#import <AVFoundation/AVFoundation.h>

@interface CodeScanner () <AVCaptureMetadataOutputObjectsDelegate>
@end

@implementation CodeScanner {
	AVCaptureSession* session_;           ///< The camera, running while this shows.
	AVCaptureVideoPreviewLayer* preview_; ///< Its picture.
	dispatch_queue_t queue_;              ///< Where the camera starts and stops, which blocks.
	BOOL done_;                           ///< Whether `ended` was told, or is about to be.
}

- (void)viewDidLoad {
	[super viewDidLoad];
	self.view.backgroundColor = UIColor.blackColor;
	queue_ = dispatch_queue_create("affrescoui.camera", DISPATCH_QUEUE_SERIAL);
	[self openCamera];
	[self addWords];
}

/// Makes the session that reads QR codes from the back camera, if there is one.
- (void)openCamera {
	AVCaptureDevice* camera = [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo];
	AVCaptureDeviceInput* input = camera ? [AVCaptureDeviceInput deviceInputWithDevice:camera error:nil] : nil;
	AVCaptureMetadataOutput* output = [[AVCaptureMetadataOutput alloc] init];
	session_ = [[AVCaptureSession alloc] init];
	if(!input || ![session_ canAddInput:input] || ![session_ canAddOutput:output]) return;
	[session_ addInput:input];
	[session_ addOutput:output];
	if(![output.availableMetadataObjectTypes containsObject:AVMetadataObjectTypeQRCode]) return;
	output.metadataObjectTypes = @[ AVMetadataObjectTypeQRCode ];
	[output setMetadataObjectsDelegate:self queue:dispatch_get_main_queue()];
	preview_ = [AVCaptureVideoPreviewLayer layerWithSession:session_];
	preview_.videoGravity = AVLayerVideoGravityResizeAspectFill;
	[self.view.layer addSublayer:preview_];
}

/// Puts the hint and the button that closes it over the picture.
- (void)addWords {
	UILabel* hint = [[UILabel alloc] init];
	hint.text = self.hint;
	hint.textColor = UIColor.whiteColor;
	hint.backgroundColor = [UIColor.blackColor colorWithAlphaComponent:0.6];
	hint.font = [UIFont preferredFontForTextStyle:UIFontTextStyleHeadline];
	hint.adjustsFontForContentSizeCategory = YES;
	hint.textAlignment = NSTextAlignmentCenter;
	hint.numberOfLines = 0;
	UIButtonConfiguration* look = [UIButtonConfiguration filledButtonConfiguration];
	look.title = self.cancel;
	look.buttonSize = UIButtonConfigurationSizeLarge;
	__weak CodeScanner* weakSelf = self;
	UIButton* cancel = [UIButton buttonWithConfiguration:look
	                                       primaryAction:[UIAction actionWithHandler:^(__kindof UIAction*) {
		                                       [weakSelf end:nil];
	                                       }]];
	UILayoutGuide* safe = self.view.safeAreaLayoutGuide;
	for(UIView* view in @[ hint, cancel ]) {
		view.translatesAutoresizingMaskIntoConstraints = NO;
		[self.view addSubview:view];
	}
	[NSLayoutConstraint activateConstraints:@[
		[hint.topAnchor constraintEqualToAnchor:safe.topAnchor constant:16],
		[hint.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:16],
		[hint.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-16],
		[hint.heightAnchor constraintGreaterThanOrEqualToConstant:44],
		[cancel.centerXAnchor constraintEqualToAnchor:safe.centerXAnchor],
		[cancel.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor constant:-24]
	]];
}

- (void)viewDidLayoutSubviews {
	[super viewDidLayoutSubviews];
	preview_.frame = self.view.bounds;
	const UIInterfaceOrientation side = self.view.window.windowScene.interfaceOrientation;
	const CGFloat angle = side == UIInterfaceOrientationLandscapeRight       ? 0.0
	                      : side == UIInterfaceOrientationLandscapeLeft      ? 180.0
	                      : side == UIInterfaceOrientationPortraitUpsideDown ? 270.0
	                                                                         : 90.0;
	if(@available(iOS 17.0, *)) {
		if([preview_.connection isVideoRotationAngleSupported:angle]) preview_.connection.videoRotationAngle = angle;
	}
}

- (void)viewWillAppear:(BOOL)animated {
	[super viewWillAppear:animated];
	AVCaptureSession* session = session_;
	dispatch_async(queue_, ^{
		[session startRunning];
	});
}

- (void)viewDidDisappear:(BOOL)animated {
	[super viewDidDisappear:animated];
	AVCaptureSession* session = session_;
	dispatch_async(queue_, ^{
		[session stopRunning];
	});
	[self end:nil]; // closed another way
}

- (void)captureOutput:(AVCaptureOutput*)output
    didOutputMetadataObjects:(NSArray<__kindof AVMetadataObject*>*)objects
              fromConnection:(AVCaptureConnection*)connection {
	for(AVMetadataObject* object in objects) {
		if(![object isKindOfClass:AVMetadataMachineReadableCodeObject.class]) continue;
		NSString* text = static_cast<AVMetadataMachineReadableCodeObject*>(object).stringValue;
		if(!done_ && text && self.accepts(text)) return [self end:text];
	}
}

/// Closes the camera and tells what it read, once.
/// @param text The text, or nil.
- (void)end:(NSString*)text {
	if(done_) return;
	done_ = YES;
	void (^ended)(NSString*) = self.ended;
	if(!self.presentingViewController) return ended(text);
	[self.presentingViewController dismissViewControllerAnimated:YES
	                                                  completion:^{
		                                                  ended(text);
	                                                  }];
}

@end
