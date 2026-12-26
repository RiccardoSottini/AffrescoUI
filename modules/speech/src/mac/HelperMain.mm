/// @file
/// The speech helper itself (runHelper(), macOS): the microphone, and Apple's recogniser on the device only, in a
/// process apart, writing frames to the host that started it.

#include "Helper.hpp"
#include "Transcript.hpp"

#include "affresco/audio/Capture.hpp"
#include "affresco/speech/Speech.hpp"

#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>
#import <Speech/Speech.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <libproc.h>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <unistd.h>
#include <utility>

namespace {

namespace speech = affresco::speech;

constexpr double lastWordsSeconds = 5.0; ///< How long the last words are waited for before those so far are the last.
constexpr double mostSeconds = 75.0;     ///< The longest the microphone is on, whatever the host does: it ends sooner.
constexpr int mostTasks = 40;            ///< Recognition tasks one session starts, one after each pause at most.

/// Writes a frame to the host, whole. A host that is gone ends the helper.
/// @param kind The frame's kind.
/// @param carried What it carries.
void write(speech::FrameKind kind, std::string_view carried) {
	static std::mutex mutex; // the audio thread writes too
	const std::string bytes = speech::frameOf(kind, carried);
	const std::scoped_lock lock(mutex);
	for(std::size_t at = 0; at < bytes.size();) {
		const ssize_t count = ::write(STDOUT_FILENO, bytes.data() + at, bytes.size() - at);
		if(count <= 0) _exit(0);
		at += static_cast<std::size_t>(count);
	}
}

/// Says what went wrong and ends.
/// @param code The problem's code.
/// @param message Its message.
[[noreturn]] void failWith(std::string_view code, std::string_view message) {
	write(speech::FrameKind::Failed, std::string(code) + "\n" + std::string(message));
	_exit(0);
}

/// Whether the program that started this one is the same program: the helper serves no other by mistake. It is no
/// protection from a hostile program the person already runs, which has other ways to act as this one: what macOS
/// protects the person's permissions with is the program's signature, with the hardened runtime.
/// @return true if it is.
bool startedByItself() {
	std::array<char, PROC_PIDPATHINFO_MAXSIZE> own{};
	std::array<char, PROC_PIDPATHINFO_MAXSIZE> parent{};
	if(::proc_pidpath(::getpid(), own.data(), own.size()) <= 0) return false;
	if(::proc_pidpath(::getppid(), parent.data(), parent.size()) <= 0) return false;
	return std::strcmp(own.data(), parent.data()) == 0;
}

} // namespace

/// Recognises what the microphone hears, on the device. Main thread, but for hear().
@interface AffrescoRecogniser : NSObject {
	SFSpeechRecognizer* recognizer_;                 ///< Apple's recogniser for the language.
	SFSpeechAudioBufferRecognitionRequest* request_; ///< What the samples go to.
	SFSpeechRecognitionTask* task_;                  ///< The task under way.
	AVAudioFormat* format_;                          ///< The samples' format.
	affresco::speech::Transcript transcript_;        ///< The text so far.
	std::mutex mutex_;                               ///< Guards request_ between the threads.
	BOOL stopped_;                                   ///< The microphone is off: the last words are awaited.
	int tasks_;                                      ///< Tasks started.
}
/// Makes one for a language.
/// @param language Its tag.
/// @return It.
- (instancetype)initWithLanguage:(NSString*)language;
/// Starts a task: what is heard from now on goes to it.
- (void)begin;
/// Takes samples, on the audio thread.
/// @param samples They.
- (void)hear:(std::span<const std::int16_t>)samples;
/// Ends the audio, and has the last words written.
- (void)finish;
@end

@implementation AffrescoRecogniser

- (instancetype)initWithLanguage:(NSString*)language {
	self = [super init];
	if(!self) return nil;
	NSLocale* const locale =
	    language.length > 0 ? [NSLocale localeWithLocaleIdentifier:language] : NSLocale.currentLocale;
	recognizer_ = [[SFSpeechRecognizer alloc] initWithLocale:locale];
	if(!recognizer_) // the language without a region it isn't known with
		recognizer_ = [[SFSpeechRecognizer alloc]
		    initWithLocale:[NSLocale
		                       localeWithLocaleIdentifier:[language componentsSeparatedByString:@"-"].firstObject]];
	if(!recognizer_) failWith("language", "macOS doesn't recognise speech in this language");
	// Apple's servers are never asked: without the language on the device, there is no recognition
	if(!recognizer_.supportsOnDeviceRecognition)
		failWith("language",
		         "macOS can't recognise this language on the device: add it under System Settings > Keyboard > "
		         "Dictation, which downloads it");
	format_ = [[AVAudioFormat alloc] initWithCommonFormat:AVAudioPCMFormatInt16
	                                           sampleRate:affresco::audio::Capture::sampleRate
	                                             channels:1
	                                          interleaved:YES];
	return self;
}

- (void)begin {
	if(++tasks_ > mostTasks) failWith("failed", "macOS keeps ending the recognition");
	if(!recognizer_.available)
		failWith("failed", "macOS's speech recognition isn't available now: try again in a moment");
	SFSpeechAudioBufferRecognitionRequest* const request = [[SFSpeechAudioBufferRecognitionRequest alloc] init];
	request.requiresOnDeviceRecognition = YES;
	request.shouldReportPartialResults = YES;
	request.taskHint = SFSpeechRecognitionTaskHintDictation;
	request.addsPunctuation = YES;
	{
		const std::scoped_lock lock(mutex_);
		request_ = request;
	}
	const int number = tasks_;
	task_ = [recognizer_ recognitionTaskWithRequest:request
	                                  resultHandler:^(SFSpeechRecognitionResult* result, NSError* error) {
		                                [self task:number gave:result error:error];
	                                  }];
}

/// Takes what a task gives.
/// @param number The task: an earlier one's last results are dropped.
/// @param result Its result, or nil.
/// @param error Its error, or nil.
- (void)task:(int)number gave:(SFSpeechRecognitionResult*)result error:(NSError*)error {
	if(number != tasks_) return;
	if(result) {
		const char* const text = result.bestTranscription.formattedString.UTF8String;
		transcript_.add(text ? text : "", result.speechRecognitionMetadata != nil);
		if(!stopped_) write(speech::FrameKind::Partial, transcript_.text());
	}
	if(!result.isFinal && !error) return;
	if(error && !speech::nobodySpoke(error.domain.UTF8String, error.code) && (!stopped_ || transcript_.text().empty()))
		failWith(speech::dictationOff(error.domain.UTF8String, error.code) ? "dictation" : "failed",
		         std::string("macOS's speech recognition failed: ") + error.localizedDescription.UTF8String);
	if(stopped_) [self end];
	// Ended by itself while the person may go on: "no speech" after a pause, or its own limit
	transcript_.next();
	dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 200 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
	  if(!self->stopped_) [self begin];
	});
}

- (void)hear:(std::span<const std::int16_t>)samples {
	AVAudioPCMBuffer* const buffer =
	    [[AVAudioPCMBuffer alloc] initWithPCMFormat:format_
	                                  frameCapacity:static_cast<AVAudioFrameCount>(samples.size())];
	if(!buffer) return;
	buffer.frameLength = static_cast<AVAudioFrameCount>(samples.size());
	std::memcpy(buffer.int16ChannelData[0], samples.data(), samples.size_bytes());
	const std::scoped_lock lock(mutex_);
	[request_ appendAudioPCMBuffer:buffer];
}

- (void)finish {
	if(stopped_) return;
	stopped_ = YES;
	{
		const std::scoped_lock lock(mutex_);
		[request_ endAudio];
	}
	if(!task_ || task_.state == SFSpeechRecognitionTaskStateCompleted) [self end];
	dispatch_after(dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(lastWordsSeconds * NSEC_PER_SEC)),
	               dispatch_get_main_queue(), ^{
		             [self end];
	               });
}

/// Writes the last words and ends the process.
- (void)end {
	write(speech::FrameKind::Final, transcript_.text());
	_exit(0);
}

@end

namespace {

/// Everything the helper keeps, for as long as it runs.
struct Helper {
	bool recognises = false;                           ///< Whether it recognises, or only gives the samples.
	NSString* language = @"";                          ///< The language.
	AffrescoRecogniser* recogniser = nil;              ///< The recogniser, if it recognises.
	std::unique_ptr<affresco::audio::Capture> capture; ///< The microphone, while it is on.
	bool stopped = false;                              ///< The host asked it to stop.

	/// Turns the microphone on: everything was allowed.
	void start() {
		if(stopped) _exit(0);
		if(recognises) {
			recogniser = [[AffrescoRecogniser alloc] initWithLanguage:language];
			[recogniser begin];
		}
		AffrescoRecogniser* const hears = recogniser;
		std::string error;
		capture = affresco::audio::Capture::open(
		    [hears](std::span<const std::int16_t> samples) { heard(hears, samples); }, error);
		if(!capture) failWith("device", "the microphone can't be opened: " + error);
		// A host that hangs can't ask for the end: on a queue of its own, which nothing here holds up
		dispatch_after(dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(mostSeconds * NSEC_PER_SEC)),
		               dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
			             _exit(0);
		               });
		write(speech::FrameKind::Started, "");
	}

	/// Takes samples, on the audio thread.
	/// @param recogniser The recogniser, or nil to give the samples themselves.
	/// @param samples They.
	static void heard(AffrescoRecogniser* recogniser, std::span<const std::int16_t> samples) {
		@autoreleasepool {
			if(!recogniser) {
				write(speech::FrameKind::Samples,
				      {reinterpret_cast<const char*>(samples.data()), samples.size_bytes()}); // NOLINT: its bytes
				return;
			}
			[recogniser hear:samples];
			const float level = std::clamp(speech::levelOf(samples), 0.0f, 1.0f);
			write(speech::FrameKind::Level, std::string(1, static_cast<char>(std::lround(level * 100.0f))));
		}
	}

	/// The host asked for the last words.
	void stop() {
		if(std::exchange(stopped, true)) return; // the last words are on their way
		if(!capture) _exit(0);                   // not on yet
		capture.reset();
		write(speech::FrameKind::Off, "");
		if(recogniser) [recogniser finish];
		else _exit(0);
	}

	/// Asks the person for speech recognition, if it wasn't asked before, then starts.
	void askSpeech() {
		[SFSpeechRecognizer requestAuthorization:^(SFSpeechRecognizerAuthorizationStatus status) {
		  dispatch_async(dispatch_get_main_queue(), ^{
			if(status == SFSpeechRecognizerAuthorizationStatusAuthorized) this->start();
			else
				failWith("permission",
					     "speech recognition isn't allowed: System Settings > Privacy & Security > Speech "
					     "Recognition");
		  });
		}];
	}

	/// Asks the person for the microphone, if they weren't asked before, then for what else it needs.
	void askMicrophone() {
		[AVCaptureDevice
		    requestAccessForMediaType:AVMediaTypeAudio
		            completionHandler:^(BOOL granted) {
			          dispatch_async(dispatch_get_main_queue(), ^{
				        if(!granted)
					        failWith("permission", "the microphone isn't allowed: System Settings > Privacy & "
							                       "Security > Microphone");
				        if(this->recognises) this->askSpeech();
				        else this->start();
			          });
		            }];
	}
};

} // namespace

std::optional<int> affresco::speech::runHelper(int argc, char** argv) {
	const std::span<char*> arguments(argv, static_cast<std::size_t>(std::max(argc, 0)));
	if(arguments.size() < 2 || std::string_view(arguments[1]) != helperArgument) return std::nullopt;
	if(!startedByItself() || arguments.size() != 4 || helperProblem()) return 2;
	static Helper helper; // the blocks below point to it until the process ends
	helper.recognises = std::string_view(arguments[2]) == helperRecognise;
	NSString* const language = [NSString stringWithUTF8String:arguments[3]];
	helper.language = language ? language : @"";
	// The host's word, or its end: the helper never outlives it
	dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
	  char byte = 0;
	  while(::read(STDIN_FILENO, &byte, 1) == 1)
		  dispatch_async(dispatch_get_main_queue(), ^{
			helper.stop();
		  });
	  _exit(0);
	});
	helper.askMicrophone();
	dispatch_main();
}
