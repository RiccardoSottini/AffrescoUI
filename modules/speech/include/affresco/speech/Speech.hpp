#pragma once

/// @file
/// The recogniser a host gives its screens (Screen::setSpeech()): the local server the person set, or else the
/// system's own recogniser on the device (macOS). Nothing is sent to another computer, and no audio is kept.

#include "affresco/core/Executor.hpp"
#include "affresco/core/Speech.hpp"
#include "affresco/speech/Server.hpp"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>

namespace affresco::speech {

/// What a host's recogniser uses.
struct RecogniserOptions {
	/// The server the person set, asked again as they may set one while an app is open; nullopt for none. It is asked
	/// at most once a second.
	std::function<std::optional<Server>()> server{};
	/// The program that runs runHelper() in its main(), usually the host itself: on macOS the microphone and the
	/// system's recogniser run in it, apart (see runHelper()). Empty: macOS has no recogniser and no microphone then.
	/// Other systems don't use it.
	std::filesystem::path helper{};
};

/// Makes a host's recogniser. Its problem() is `setup` where only a server can recognise and none is set, and `none` in
/// a build without audio (the browser's, AFFRESCOUI_AUDIO=OFF).
/// @param executor Runs its handlers on the main thread; outlives it.
/// @param options What it uses.
/// @return It.
[[nodiscard]] std::shared_ptr<Recogniser> createRecogniser(Executor& executor, RecogniserOptions options);

/// Runs this process as the speech helper, if it was started as one: what a host's main() calls first.
///
/// macOS ends a program that asks for the microphone or for speech recognition when the program answerable for it (a
/// terminal, an editor) doesn't say why it wants them, and a host must not end with its screens. So both run in a
/// second process, answerable for itself, which carries the reasons (NSMicrophoneUsageDescription and
/// NSSpeechRecognitionUsageDescription in the Info.plist embedded in the program): if macOS ends it, the listening
/// fails with an error. It ends with its host, has the microphone on for 75 seconds at most, and writes nothing but its
/// answers to it. It refuses a parent that isn't the same program, which guards against mistakes only: a hostile
/// program the person already runs isn't kept from the permissions they gave this one by that, but by signing the
/// program with the hardened runtime, which a host that is distributed should do.
/// @param argc main()'s.
/// @param argv main()'s.
/// @return The exit code if it was the helper; nullopt to go on as the host, always so on other systems.
[[nodiscard]] std::optional<int> runHelper(int argc, char** argv);

} // namespace affresco::speech
