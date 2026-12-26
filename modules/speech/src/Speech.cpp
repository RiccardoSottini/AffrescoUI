/// @file
/// The host's recogniser: the local server the person set, or else the system's own (Speech.hpp).

#include "affresco/speech/Speech.hpp"

#include "Microphone.hpp"
#include "ServerRecogniser.hpp"

#if defined(__APPLE__)
#include "mac/Helper.hpp"
#else
#include "affresco/audio/Capture.hpp"
#endif

#include "affresco/net/Client.hpp"

#include <chrono>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace affresco::speech {

namespace {

/// Asks the server first, if the person set one, and the system's recogniser otherwise.
class HostRecogniser final : public Recogniser {
public:
	/// Makes it.
	/// @param executor Runs the handlers on the main thread.
	/// @param options See RecogniserOptions.
	HostRecogniser(Executor& executor, RecogniserOptions options)
	    : executor_(executor), options_(std::move(options)), microphone_(systemMicrophone(executor, options_.helper)) {
#if defined(__APPLE__)
		if(!options_.helper.empty()) system_ = std::make_unique<SystemRecogniser>(executor, options_.helper);
#endif
	}

	/// @copydoc affresco::speech::Recogniser::problem
	[[nodiscard]] std::optional<Problem> problem() const override {
		if(!microphone_) return Problem{"none", "this program can't use the microphone"};
		if(const std::optional<Server> server = serverNow()) {
			try {
				(void)cleanServerUrl(server->baseUrl);
				return std::nullopt;
			} catch(const std::exception& error) {
				return Problem{"setup", error.what()};
			}
		}
		if(system_) return system_->problem();
		return Problem{"setup", "set a speech-to-text server in the AffrescoUI Launcher's Settings"};
	}

	/// @copydoc affresco::speech::Recogniser::listen
	[[nodiscard]] std::unique_ptr<Session> listen(Request request, Handlers handlers) override {
		asked_ = {}; // what the person set a moment ago counts
		const std::optional<Server> server = serverNow();
		if(!server && system_) return system_->listen(std::move(request), std::move(handlers));
		// No proxy: what is said goes from this computer to itself
		if(!network_) network_ = std::make_unique<net::Client>(executor_, net::ClientOptions{.proxy = ""});
		return ServerRecogniser(executor_, *network_, microphone_, server.value_or(Server{}))
		    .listen(std::move(request), std::move(handlers));
	}

private:
	/// The server the person set, asked again at most once a second.
	/// @return It, or nullopt.
	[[nodiscard]] std::optional<Server> serverNow() const {
		const auto now = std::chrono::steady_clock::now();
		if(options_.server &&
		   (asked_ == std::chrono::steady_clock::time_point{} || now - asked_ > std::chrono::seconds(1))) {
			asked_ = now;
			server_ = options_.server();
		}
		return server_;
	}

	Executor& executor_;                                    ///< See the constructor.
	RecogniserOptions options_;                             ///< See the constructor.
	OpenMicrophone microphone_;                             ///< The microphone; empty for none.
	std::unique_ptr<Recogniser> system_;                    ///< The system's recogniser, where there is one.
	std::unique_ptr<net::Client> network_;                  ///< Reaches the server; made at the first need.
	mutable std::optional<Server> server_;                  ///< The server, as last asked.
	mutable std::chrono::steady_clock::time_point asked_{}; ///< When it was.
};

} // namespace

std::shared_ptr<Recogniser> createRecogniser(Executor& executor, RecogniserOptions options) {
	return std::make_shared<HostRecogniser>(executor, std::move(options));
}

#if !defined(__APPLE__)

namespace {

/// The microphone, through the audio module.
class SystemCapture final : public Microphone {
public:
	/// Turns it on.
	/// @param executor Runs started and failed on the main thread.
	/// @param events What hears it.
	SystemCapture(Executor& executor, const MicrophoneEvents& events) {
		std::string error;
		capture_ = audio::Capture::open(events.samples, error);
		executor.post([alive = std::weak_ptr<bool>(alive_), events, error, on = capture_ != nullptr] {
			if(alive.expired()) return;
			if(on && events.started) events.started();
			else if(!on && events.failed) events.failed({"device", "the microphone can't be opened: " + error});
		});
	}

private:
	std::shared_ptr<bool> alive_ = std::make_shared<bool>(true); ///< What was posted does nothing once it is gone.
	std::unique_ptr<audio::Capture> capture_;                    ///< The device, or nullptr if it can't be opened.
};

} // namespace

OpenMicrophone systemMicrophone(Executor& executor, const std::filesystem::path& /*helper*/) {
	return [&executor](const MicrophoneEvents& events) -> std::unique_ptr<Microphone> {
		return std::make_unique<SystemCapture>(executor, events);
	};
}

std::optional<int> runHelper(int /*argc*/, char** /*argv*/) { return std::nullopt; }

#endif

} // namespace affresco::speech
