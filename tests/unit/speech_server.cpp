/// @file
/// Speech recognised by a server on the person's own computer (modules/ui/speech): what is sent (a WAV file in memory,
/// to the loopback only), what is read back, and a session against a stub server on the loopback, with a microphone
/// that gives what a test has it give. No device is opened and nothing is recorded.

#include "Frames.hpp"
#include "NetServer.hpp"
#include "ServerRecogniser.hpp"
#include "Transcript.hpp"
#if defined(__APPLE__) && defined(AFFRESCOUI_TEST_SPEECH_HELPER)
#include "mac/Helper.hpp"
#endif

#include <affresco/core/Json.hpp>
#include <affresco/net/Client.hpp>
#include <affresco/speech/Server.hpp>
#include <affresco/speech/Speech.hpp>

#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using affresco::test::httpResponse;
using affresco::test::LocalServer;
using affresco::test::readRequest;
using affresco::test::ServedRequest;
using affresco::test::ThreadExecutor;
namespace net = affresco::net;
namespace speech = affresco::speech;

namespace {

/// A tone, loud enough to be a voice.
/// @param seconds How long.
/// @param loudness Its peak, from 0 to 1.
/// @return Its samples.
std::vector<std::int16_t> tone(double seconds, double loudness = 0.3) {
	std::vector<std::int16_t> samples(static_cast<std::size_t>(seconds * 16'000.0));
	for(std::size_t i = 0; i < samples.size(); ++i)
		samples[i] = static_cast<std::int16_t>(
		    std::sin(static_cast<double>(i) * 440.0 * 2.0 * std::numbers::pi / 16'000.0) * loudness * 32'767.0);
	return samples;
}

/// A microphone a test speaks into.
struct FakeMicrophone {
	/// What it shares with the open one.
	struct Shared {
		bool on = false;                   ///< It is on.
		speech::MicrophoneEvents events{}; ///< What hears it.
	};
	std::shared_ptr<Shared> shared = std::make_shared<Shared>(); ///< See Shared.

	/// It, on until it is destroyed.
	class Open final : public speech::Microphone {
	public:
		/// Turns it on.
		/// @param shared What it shares.
		explicit Open(std::shared_ptr<Shared> shared) : shared_(std::move(shared)) { shared_->on = true; }
		~Open() override { shared_->on = false; }
		Open(const Open&) = delete;
		Open(Open&&) = delete;
		Open& operator=(const Open&) = delete;
		Open& operator=(Open&&) = delete;

	private:
		std::shared_ptr<Shared> shared_; ///< See the constructor.
	};

	/// What opens it.
	/// @return It.
	[[nodiscard]] speech::OpenMicrophone open() const {
		return [shared = shared](speech::MicrophoneEvents events) -> std::unique_ptr<speech::Microphone> {
			shared->events = std::move(events);
			return std::make_unique<Open>(shared);
		};
	}
};

/// A stub server that answers every transcription with the same text, and keeps what it was sent.
struct StubServer {
	std::mutex mutex;                    ///< Guards the rest.
	std::vector<ServedRequest> requests; ///< What it was sent.
	std::string response;                ///< What it answers.
	LocalServer server;                  ///< The socket.

	/// Starts it.
	/// @param answer The whole HTTP response.
	explicit StubServer(std::string answer)
	    : response(std::move(answer)), server([this](net::tcp::Connection& connection) {
		      ServedRequest request = readRequest(connection);
		      const std::scoped_lock lock(mutex);
		      requests.push_back(std::move(request));
		      (void)connection.send(response, std::chrono::seconds{5});
	      }) {}

	/// Its base URL.
	/// @return It.
	[[nodiscard]] std::string url() const { return server.origin() + "/v1"; }
};

/// A session with a server, and what it told.
struct Listening {
	ThreadExecutor executor;                                        ///< The main thread.
	net::Client network{executor, net::ClientOptions{.proxy = ""}}; ///< Reaches the server.
	FakeMicrophone microphone;                                      ///< What is spoken into.
	speech::ServerRecogniser recogniser;                            ///< The recogniser.
	std::vector<std::string> partials;                              ///< The words so far, each time.
	std::vector<float> levels;                                      ///< The levels.
	bool off = false;                                               ///< It said that the microphone is off.
	std::optional<std::string> last;                                ///< The last words.
	std::optional<speech::Problem> problem;                         ///< What went wrong.
	std::unique_ptr<speech::Session> session;                       ///< The session.

	/// Starts one.
	/// @param url The server's base URL.
	/// @param language The language spoken.
	explicit Listening(const std::string& url, const std::string& language = "fr-CA")
	    : recogniser(executor, network, microphone.open(), {url, "whisper-1"}) {
		speech::Handlers handlers;
		handlers.partial = [this](const std::string& text) { partials.push_back(text); };
		handlers.level = [this](float level) { levels.push_back(level); };
		handlers.off = [this] { off = !microphone.shared->on && !last; };
		handlers.finished = [this](const std::string& text) { last = text; };
		handlers.failed = [this](const speech::Problem& why) { problem = why; };
		session = recogniser.listen({language}, std::move(handlers));
	}

	/// Speaks.
	/// @param samples What.
	void say(const std::vector<std::int16_t>& samples) const { microphone.shared->events.samples(samples); }
	/// Stops, and waits for the last words or a problem.
	void stop() {
		session->stop();
		executor.runUntil([this] { return last || problem; });
	}
};

} // namespace

TEST_CASE("speech server: only a loopback address is taken") {
	CHECK(speech::cleanServerUrl("http://127.0.0.1:8080/v1/") == "http://127.0.0.1:8080/v1");
	CHECK(speech::cleanServerUrl("http://localhost:8080/v1") == "http://localhost:8080/v1");
	CHECK(speech::cleanServerUrl("http://[::1]:8080/v1") == "http://[::1]:8080/v1");
	for(const char* url :
	    {"https://api.example.com/v1", "http://192.168.1.4:8080/v1", "http://127.0.0.1.example.com/v1",
	     "http://localhost@example.com/v1", "ftp://127.0.0.1/", "file:///etc/passwd", "", "127.0.0.1",
	     "http://127.0.0.1:8080/v1?key=1", "http://127.0.0.1:8080/v1#a"})
		CHECK_THROWS_AS((void)speech::cleanServerUrl(url), std::runtime_error);
	CHECK_THROWS_AS((void)speech::cleanServerUrl("http://127.0.0.1/" + std::string(600, 'a')), std::runtime_error);
}

TEST_CASE("speech server: samples as a WAV file") {
	const std::vector<std::int16_t> samples{0, 1, -1, 32767, -32768};
	const std::string wav = speech::wavOf(samples);
	REQUIRE(wav.size() == 44 + 10);
	CHECK(wav.substr(0, 4) == "RIFF");
	CHECK(wav.substr(4, 4) == std::string("\x2E\0\0\0", 4)); // 36 + 10
	CHECK(wav.substr(8, 8) == "WAVEfmt ");
	CHECK(wav.substr(20, 2) == std::string("\1\0", 2));         // PCM
	CHECK(wav.substr(22, 2) == std::string("\1\0", 2));         // mono
	CHECK(wav.substr(24, 4) == std::string("\x80\x3E\0\0", 4)); // 16,000 a second
	CHECK(wav.substr(40, 4) == std::string("\x0A\0\0\0", 4));
	CHECK(wav.substr(44) == std::string("\0\0\1\0\xFF\xFF\xFF\x7F\0\x80", 10));
}

TEST_CASE("speech server: a request is a form with the file, bounded") {
	const auto request = speech::transcriptionRequest({"http://127.0.0.1:8080/v1", "tiny"}, tone(80.0), "fr-CA");
	CHECK(request.method == "POST");
	CHECK(request.url == "http://127.0.0.1:8080/v1/audio/transcriptions");
	CHECK(request.maxBodyBytes == speech::maxServerAnswer);
	CHECK(request.body.find("name=\"language\"\r\n\r\nfr\r\n") != std::string::npos);
	CHECK(request.body.find("name=\"model\"\r\n\r\ntiny\r\n") != std::string::npos);
	CHECK(request.body.size() < static_cast<std::size_t>(speech::maxServerSeconds) * 32'000 + 2'000); // cut
	CHECK_THROWS_AS((void)speech::transcriptionRequest({"https://example.com/v1", ""}, tone(1.0), ""),
	                std::runtime_error);
	// A model's name can't add a part of its own to the form
	const auto hostile = speech::transcriptionRequest({"http://127.0.0.1:8080/v1", "a\r\n--x\r\nb"}, tone(1.0), "");
	CHECK(hostile.body.find("a\r\n--x") == std::string::npos);
}

TEST_CASE("speech server: answers are read with care") {
	CHECK(speech::transcriptOf(R"({"text": " Make it calmer. "})").value_or("?").find("Make it calmer.") !=
	      std::string::npos);
	CHECK(speech::transcriptOf(R"({"text": " [BLANK_AUDIO] "})").value_or("?").find("BLANK") == std::string::npos);
	const auto words = [](const char* text) {
		return speech::transcriptOf(affresco::json{{"text", text}}.dump()).value_or("?");
	};
	CHECK(words("(Music) go [NO SPEECH]") == " go ");
	CHECK(words("add a [TODO] (FIXME)") == "add a [TODO] (FIXME)");
	CHECK(speech::transcriptOf(R"({"text": "a (b) c"})").value_or("?").find("(b)") != std::string::npos);
	for(const char* body : {"", "hello", "[]", "{}", R"({"text": 3})", R"({"error": "no"})", R"({"text": "a)"})
		CHECK_FALSE(speech::transcriptOf(body));
	CHECK_FALSE(speech::transcriptOf(std::string(100'000, '['))); // nested past any limit
}

TEST_CASE("speech server: a session sends what was said to the server, and gives its words") {
	StubServer stub(httpResponse("200 OK", R"({"text": "rends-le plus calme"})"));
	Listening person(stub.url());
	CHECK(person.microphone.shared->on);
	person.say(tone(1.6));
	person.executor.runUntil([&] { return !person.partials.empty(); });
	REQUIRE(person.partials.size() == 1);
	CHECK(person.partials[0] == "rends-le plus calme");
	REQUIRE_FALSE(person.levels.empty());
	CHECK(person.levels[0] > 0.5f); // a voice

	person.say(tone(0.5));
	person.stop();
	CHECK_FALSE(person.microphone.shared->on);
	CHECK(person.off); // told before the last words
	CHECK(person.last.value_or("") == "rends-le plus calme");
	const std::scoped_lock lock(stub.mutex);
	REQUIRE(stub.requests.size() == 2);
	CHECK(stub.requests[1].head.starts_with("POST /v1/audio/transcriptions HTTP/1.1"));
	CHECK(stub.requests[1].body.size() > 2.1 * 32'000); // the whole of it, not only what is new
	CHECK(stub.requests[1].body.find("RIFF") != std::string::npos);
}

TEST_CASE("speech server: nothing is sent for a quiet room") {
	const StubServer stub(httpResponse("200 OK", R"({"text": "Thank you for watching"})"));
	Listening person(stub.url());
	person.say(tone(3.0, 0.0005));
	person.stop();
	CHECK(person.off);
	CHECK(person.last.value_or("no last words").empty());
	CHECK(stub.server.connections() == 0);
}

TEST_CASE("speech server: a server that fails, lies or floods ends in a problem") {
	const auto problemWith = [](const std::string& response) {
		const StubServer stub(response);
		Listening person(stub.url());
		person.say(tone(1.0));
		person.stop();
		CHECK_FALSE(person.last);
		return person.problem.value_or(speech::Problem{}).code;
	};
	CHECK(problemWith(httpResponse("500 Internal Server Error", "no")) == "failed");
	CHECK(problemWith(httpResponse("200 OK", "<html></html>")) == "failed");
	CHECK(problemWith(httpResponse("200 OK", std::string(speech::maxServerAnswer + 10, ' '))) == "failed");
	// A redirect off the loopback isn't followed: what was said stays here
	CHECK(problemWith(httpResponse("307 Temporary Redirect", "", "Location: https://example.com/take\r\n")) ==
	      "failed");
	CHECK(problemWith("garbage") == "failed");
}

TEST_CASE("speech server: a session destroyed forgets everything, and no handler runs") {
	const StubServer stub(httpResponse("200 OK", R"({"text": "late"})"));
	Listening person(stub.url());
	person.say(tone(2.0));
	person.session.reset();
	CHECK_FALSE(person.microphone.shared->on);
	bool ran = false;
	person.executor.post([&] { ran = true; });
	person.executor.runUntil([&] { return ran; });
	CHECK(person.partials.empty());
	CHECK_FALSE(person.last);
	CHECK_FALSE(person.problem);
}

TEST_CASE("speech: the utterances of a recogniser read as one text") {
	speech::Transcript transcript;
	transcript.add("make", false);
	transcript.add("make the board", false);
	CHECK(transcript.text() == "make the board");
	transcript.add("Make the board calmer.", true);
	transcript.add("and", false); // the next utterance
	CHECK(transcript.text() == "Make the board calmer. and");
	transcript.next();
	transcript.add("bluer", false);
	CHECK(transcript.text() == "Make the board calmer. and bluer");
}

TEST_CASE("speech: only an error that says nobody spoke lets macOS's recogniser go on") {
	CHECK(speech::nobodySpoke("kAFAssistantErrorDomain", 1110));
	CHECK_FALSE(speech::nobodySpoke("kAFAssistantErrorDomain", 1101));
	CHECK_FALSE(speech::nobodySpoke("SFSpeechErrorDomain", 1110));
	CHECK_FALSE(speech::nobodySpoke("", 0));
}

TEST_CASE("speech: Dictation turned off in the system's settings is told apart from other errors") {
	CHECK(speech::dictationOff("kLSRErrorDomain", 201));
	CHECK_FALSE(speech::dictationOff("kLSRErrorDomain", 300));
	CHECK_FALSE(speech::dictationOff("kAFAssistantErrorDomain", 201));
}

#if defined(__APPLE__) && defined(AFFRESCOUI_TEST_SPEECH_HELPER)
TEST_CASE("speech: the macOS helper gets the person's folders and language, and no secret of the host's") {
	const std::array<const char*, 6> own{"HOME=/Users/p",      "SOME_API_KEY=secret",
	                                     "LANG=en_GB.UTF-8",   "DYLD_INSERT_LIBRARIES=/x",
	                                     "HOMEBREW_PREFIX=/y", nullptr};
	CHECK(speech::helperEnvironment(own.data()) == std::vector<std::string>{"HOME=/Users/p", "LANG=en_GB.UTF-8"});
	CHECK(speech::helperEnvironment(nullptr).empty());
}
#endif

TEST_CASE("speech: the helper's frames, however they arrive, and what isn't one") {
	using Kind = speech::FrameKind;
	const std::string bytes = speech::frameOf(Kind::Started, "") + speech::frameOf(Kind::Partial, "make it") +
	                          speech::frameOf(Kind::Off, "") + speech::frameOf(Kind::Final, "");
	std::string kinds;
	std::vector<std::string> carried;
	const auto keep = [&](Kind kind, std::string_view what) {
		kinds += static_cast<char>(kind);
		carried.emplace_back(what);
	};
	speech::FrameReader reader;
	for(const char byte : bytes) CHECK(reader.read(std::string_view(&byte, 1), keep));
	CHECK(kinds == "SPOF");
	CHECK(carried == std::vector<std::string>{"", "make it", "", ""});

	speech::FrameReader unknown;
	CHECK_FALSE(unknown.read("GET / HTTP/1.1\r\n", keep));
	CHECK_FALSE(unknown.read(bytes, keep)); // and nothing more is read
	speech::FrameReader flooded;
	CHECK_FALSE(flooded.read(std::string("P\xFF\xFF\xFF\x7F", 5), keep));
	CHECK(kinds == "SPOF");
}

TEST_CASE("speech: the host's recogniser says what is missing without opening anything") {
	ThreadExecutor executor;
	speech::RecogniserOptions options; // no helper: macOS has no microphone then
	const auto recogniser = speech::createRecogniser(executor, std::move(options));
	const std::string code = recogniser->problem().value_or(speech::Problem{}).code;
	CHECK((code == "none" || code == "setup"));
	char name[] = "affrescoui_launcher";          // NOLINT(modernize-avoid-c-arrays): main()'s own argument
	char* arguments[] = {name, nullptr};          // NOLINT(modernize-avoid-c-arrays): main()'s own arguments
	CHECK_FALSE(speech::runHelper(1, arguments)); // an ordinary start goes on as the host
}
