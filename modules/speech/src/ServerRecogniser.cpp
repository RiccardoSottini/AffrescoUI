/// @file
/// speech::ServerRecogniser: the microphone's samples gathered, and sent to a local server for their words.

#include "ServerRecogniser.hpp"

#include "affresco/net/Url.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace affresco::speech {

namespace {

constexpr std::size_t sampleRate = 16000;                           ///< Samples a second.
constexpr std::size_t maxSamples = sampleRate * maxServerSeconds;   ///< The most kept; what comes after is dropped.
constexpr std::size_t interimSamples = sampleRate + sampleRate / 2; ///< New audio before the words are asked again.
constexpr std::size_t leastSamples = sampleRate / 4;                ///< Less audio than this holds no word.
constexpr float someone = 0.2f; ///< The level at which there is something to transcribe: silence makes models invent.

/// What the microphone's thread and the main thread share.
struct Heard {
	std::mutex mutex;                  ///< Guards the rest.
	std::vector<std::int16_t> samples; ///< What was heard.
	float level = 0.0f;                ///< The loudest block since the main thread looked.
	bool loud = false;                 ///< Something was loud enough to be speech.
	bool told = false;                 ///< The main thread is to look soon.
};

/// A session with a server.
class ServerSession final : public Session {
public:
	/// Turns the microphone on.
	/// @param executor Runs work on the main thread.
	/// @param network Reaches the server.
	/// @param microphone Opens the microphone.
	/// @param server The server.
	/// @param request What to recognise.
	/// @param handlers What hears it.
	ServerSession(Executor& executor, network::Network& network, const OpenMicrophone& microphone, Server server,
	              Request request, Handlers handlers)
	    : executor_(executor), network_(network), server_(std::move(server)), request_(std::move(request)),
	      handlers_(std::move(handlers)) {
		heard_->samples.reserve(maxSamples); // the audio thread allocates nothing
		MicrophoneEvents events;
		events.started = [this] {
			if(handlers_.started) handlers_.started();
		};
		events.failed = [this](const Problem& problem) { fail(problem); };
		events.samples = [heard = heard_, alive = std::weak_ptr<bool>(alive_),
		                  this](std::span<const std::int16_t> samples) {
			if(!gather(*heard, samples)) return;
			executor_.post([alive, this] { // executor_ outlives the microphone, which this owns
				if(!alive.expired()) look();
			});
		};
		microphone_ = microphone(std::move(events));
	}
	~ServerSession() override {
		alive_.reset();
		microphone_.reset(); // waits for its thread
	}
	ServerSession(const ServerSession&) = delete;
	ServerSession(ServerSession&&) = delete;
	ServerSession& operator=(const ServerSession&) = delete;
	ServerSession& operator=(ServerSession&&) = delete;

	/// @copydoc affresco::speech::Session::stop
	void stop() override {
		if(stopped_) return;
		stopped_ = true;
		microphone_.reset();
		executor_.post([alive = std::weak_ptr<bool>(alive_), this] {
			if(alive.expired()) return;
			const auto off = handlers_.off; // it may destroy this
			if(off) off();
		});
		transfer_.reset(); // the last request replaces it
		std::vector<std::int16_t> samples;
		bool loud = false;
		{
			const std::scoped_lock lock(heard_->mutex);
			samples = std::exchange(heard_->samples, {});
			loud = heard_->loud;
		}
		if(!loud || samples.size() < leastSamples) {
			executor_.post([alive = std::weak_ptr<bool>(alive_), this] {
				if(!alive.expired()) finish("");
			});
			return;
		}
		ask(samples);
	}

private:
	/// Keeps a block of samples, on the microphone's thread.
	/// @param heard Where.
	/// @param samples The block.
	/// @return Whether the main thread is to be told.
	static bool gather(Heard& heard, std::span<const std::int16_t> samples) {
		const float level = levelOf(samples);
		const std::scoped_lock lock(heard.mutex);
		const std::size_t room = maxSamples - std::min(maxSamples, heard.samples.size());
		const auto kept = samples.first(std::min(room, samples.size()));
		heard.samples.insert(heard.samples.end(), kept.begin(), kept.end());
		heard.level = std::max(heard.level, level);
		heard.loud = heard.loud || level >= someone;
		return !std::exchange(heard.told, true);
	}

	/// Looks at what was heard since the last time: tells the level, and asks for the words so far now and then.
	void look() {
		if(stopped_) return;
		std::vector<std::int16_t> samples;
		float level = 0.0f;
		{
			const std::scoped_lock lock(heard_->mutex);
			heard_->told = false;
			level = std::exchange(heard_->level, 0.0f);
			if(!transfer_ && heard_->loud && heard_->samples.size() >= asked_ + interimSamples)
				samples = heard_->samples;
		}
		if(!samples.empty()) {
			asked_ = samples.size();
			ask(samples);
		}
		if(handlers_.level) handlers_.level(level); // last: it may destroy this
	}

	/// Asks the server for the words of samples: the last ones once stopped, else those so far.
	/// @param samples The samples.
	void ask(std::span<const std::int16_t> samples) {
		network::Handlers handlers;
		handlers.done = [this](const network::Response& response) { answered(response.body); };
		handlers.failed = [this](const network::Failure& failure) {
			transfer_.reset();
			// While speaking, the next request may do better; the last one is what counts
			if(stopped_) fail({"failed", "the speech server didn't answer: " + failure.message});
		};
		try {
			transfer_ = network_.start(transcriptionRequest(server_, samples, request_.language), std::move(handlers));
		} catch(const std::exception& error) { // edited by hand since problem() looked
			executor_.post([alive = std::weak_ptr<bool>(alive_), this, why = std::string(error.what())] {
				if(!alive.expired()) fail({"setup", why});
			});
		}
	}

	/// Takes the server's answer.
	/// @param body It.
	void answered(const std::string& body) {
		const std::optional<std::string> text = transcriptOf(body);
		transfer_.reset();
		if(stopped_ && text) finish(*text);
		else if(stopped_) fail({"failed", "the speech server answered something else than a transcription"});
		else if(text) {
			const auto partial = handlers_.partial; // it may destroy this
			if(partial) partial(*text);
		}
	}

	/// Ends with the last words.
	/// @param text They.
	void finish(const std::string& text) {
		if(std::exchange(ended_, true)) return;
		const auto finished = handlers_.finished; // it may destroy this
		if(finished) finished(text);
	}

	/// Ends for a problem.
	/// @param problem The problem.
	void fail(const Problem& problem) {
		if(std::exchange(ended_, true)) return;
		stopped_ = true;
		microphone_.reset();
		const auto failed = handlers_.failed; // it may destroy this
		if(failed) failed(problem);
	}

	Executor& executor_;                                         ///< See the constructor.
	network::Network& network_;                                  ///< See the constructor.
	Server server_;                                              ///< See the constructor.
	Request request_;                                            ///< See the constructor.
	Handlers handlers_;                                          ///< See the constructor.
	std::shared_ptr<bool> alive_ = std::make_shared<bool>(true); ///< Tasks posted do nothing once it is gone.
	std::shared_ptr<Heard> heard_ = std::make_shared<Heard>();   ///< What the microphone gives.
	std::unique_ptr<network::Transfer> transfer_;                ///< The request under way, or nullptr.
	std::size_t asked_ = 0;                                      ///< How many samples the last request held.
	bool stopped_ = false;                                       ///< The microphone is off.
	bool ended_ = false;                                         ///< finished or failed was called.
	std::unique_ptr<Microphone> microphone_; ///< The microphone, while it is on (last: destroyed first).
};

} // namespace

float levelOf(std::span<const std::int16_t> samples) noexcept {
	if(samples.empty()) return 0.0f;
	double sum = 0.0;
	for(const std::int16_t sample : samples) {
		const double value = static_cast<double>(sample) / 32768.0;
		sum += value * value;
	}
	const double decibels = 10.0 * std::log10(sum / static_cast<double>(samples.size()) + 1e-12);
	return static_cast<float>(std::clamp((decibels + 60.0) / 50.0, 0.0, 1.0)); // -60 dB is a quiet room, -30 dB speech
}

ServerRecogniser::ServerRecogniser(Executor& executor, network::Network& network, OpenMicrophone microphone,
                                   Server server)
    : executor_(executor), network_(network), microphone_(std::move(microphone)), server_(std::move(server)) {}

std::optional<Problem> ServerRecogniser::problem() const {
	if(!microphone_) return Problem{"none", "this build has no microphone"};
	try {
		(void)cleanServerUrl(server_.baseUrl);
	} catch(const std::exception& error) {
		return Problem{"setup", error.what()};
	}
	return std::nullopt;
}

std::unique_ptr<Session> ServerRecogniser::listen(Request request, Handlers handlers) {
	const std::optional<net::Url> url = net::parseUrl(server_.baseUrl);
	if(url && net::isLoopback(url->host)) (void)network_.allow(url->scheme + "://" + url->authority());
	return std::make_unique<ServerSession>(executor_, network_, microphone_, server_, std::move(request),
	                                       std::move(handlers));
}

} // namespace affresco::speech
