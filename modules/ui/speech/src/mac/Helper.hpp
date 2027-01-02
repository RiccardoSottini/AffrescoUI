#pragma once

/// @file
/// The speech helper as the host sees it (macOS): the process that has the microphone and the system's recogniser, and
/// the recogniser and the microphone made of it. See runHelper() for why it is apart.

#include "Frames.hpp"
#include "Microphone.hpp"

#include "affresco/core/Executor.hpp"
#include "affresco/core/Speech.hpp"

#include <array>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace affresco::speech {

/// The argument a helper is started with, before its mode and its language.
inline constexpr const char* helperArgument = "--speech-helper";
/// The mode that writes samples only.
inline constexpr const char* helperMicrophone = "microphone";
/// The mode that recognises on the device.
inline constexpr const char* helperRecognise = "recognise";

/// A helper running. Destroying it ends the process, and with it the microphone, at once; nothing is called after that.
/// Main thread only.
class HelperProcess {
public:
	/// What a helper tells, on the main thread.
	struct Events {
		std::function<void(FrameKind kind, const std::string& carried)> frame; ///< Each frame, in order.
		std::function<void()> ended; ///< The process ended by itself, or was ended by the system; after its frames.
	};

	/// Starts one.
	/// @param executor Runs the events on the main thread; outlives it.
	/// @param program The program to run.
	/// @param mode helperMicrophone or helperRecognise.
	/// @param language The language to recognise, or "".
	/// @param events What hears it.
	HelperProcess(Executor& executor, const std::filesystem::path& program, const std::string& mode,
	              const std::string& language, Events events);
	~HelperProcess();
	HelperProcess(const HelperProcess&) = delete;
	HelperProcess(HelperProcess&&) = delete;
	HelperProcess& operator=(const HelperProcess&) = delete;
	HelperProcess& operator=(HelperProcess&&) = delete;

	/// Asks it to turn the microphone off and write its last text.
	void stop() const;

private:
	/// Reads the helper's output until it ends, on its own thread.
	void read();
	/// Posts an event to the main thread, unless this is gone by then.
	/// @param event The event.
	void post(std::function<void()> event);
	/// Waits until the helper wrote something or ended, or this is being destroyed.
	/// @return true if there may be something to read.
	[[nodiscard]] bool waitForOutput() const;

	Executor& executor_; ///< See the constructor.
	Events events_;      ///< See the constructor.
	int process_ = -1;   ///< The process, or -1 if it didn't start.
	int input_ = -1;     ///< Its standard input: a byte stops it, its end ends it.
	int output_ = -1;    ///< Its standard output.
	/// A pipe the destructor writes to, which ends read(). The output's own end isn't enough: a program the host starts
	/// at the same moment, on another thread, may have got a copy of its other end.
	std::array<int, 2> wake_{-1, -1};
	std::thread reader_; ///< Runs read().
	std::shared_ptr<bool> alive_ = std::make_shared<bool>(true); ///< Events posted do nothing once it is gone.
};

/// The system's own recogniser, on the device only, in a helper.
class SystemRecogniser final : public Recogniser {
public:
	/// Makes it.
	/// @param executor Runs its handlers on the main thread; outlives its sessions.
	/// @param helper The helper's program.
	SystemRecogniser(Executor& executor, std::filesystem::path helper);
	/// @copydoc affresco::speech::Recogniser::problem
	[[nodiscard]] std::optional<Problem> problem() const override;
	/// @copydoc affresco::speech::Recogniser::listen
	[[nodiscard]] std::unique_ptr<Session> listen(Request request, Handlers handlers) override;

private:
	Executor& executor_;           ///< See the constructor.
	std::filesystem::path helper_; ///< See the constructor.
};

/// What a helper gets of the host's environment: the person's folders and language, and nothing else (no key, token or
/// setting of the host's or of the shell it was started from).
/// @param environment The host's, ended by a nullptr.
/// @return The "NAME=value" texts it gets.
[[nodiscard]] std::vector<std::string> helperEnvironment(const char* const* environment);

/// Whether this program says why it wants the microphone and speech recognition, as its helper must: the texts macOS
/// asks for, in the Info.plist of its bundle or embedded in it. It asks nobody.
/// @return Why the helper can't be used, or nullopt.
[[nodiscard]] std::optional<Problem> helperProblem();

} // namespace affresco::speech
