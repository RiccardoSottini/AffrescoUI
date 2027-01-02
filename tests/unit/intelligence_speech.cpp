/// @file
/// The settings' natives for a speech-to-text server on the person's computer (modules/ui/intelligence,
/// `intelligence.speech`, `saveSpeech` and `testSpeech`): only a loopback address is taken, it is kept beside the
/// providers and removed by an empty one, and a test sends silence, once. A fake network; no real server.

#include "AgentHarness.hpp"
#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/intelligence/Intelligence.hpp>
#include <affresco/intelligence/Settings.hpp>

#include <doctest/doctest.h>

#include <memory>
#include <mutex>
#include <string>
#include <utility>

using affresco::json;
using agentharness::DataFolder;
using agentharness::FakeNetwork;
using agentharness::FakeServer;
namespace intelligence = affresco::intelligence;
namespace network = affresco::network;

namespace {

/// A screen with the settings' natives, a fake network and an action per native.
struct SpeechSettings {
	DataFolder data;                                                     ///< intelligence.json.
	affresco::detail::ManualClock clock;                                 ///< The window's clock.
	std::unique_ptr<affresco::Window> window;                            ///< A headless window.
	affresco::Screen screen;                                             ///< The screen.
	std::shared_ptr<FakeServer> server = std::make_shared<FakeServer>(); ///< The network's other end.

	/// Builds it.
	SpeechSettings()
	    : window(affresco::detail::createHeadlessWindow(400, 300, clock)),
	      screen(affresco::Screen::fromString(R"({"format": "affrescoui-screen", "version": 2,
		"state": {"out": null, "error": ""},
		"actions": {
			"speech": [{"call": "intelligence.speech", "into": "state.out"}],
			"save": [{"call": "intelligence.saveSpeech", "with": "{{event}}", "into": "state.out",
			          "onError": [{"set": "state.error", "to": "{{error}}"}]}],
			"test": [{"call": "intelligence.testSpeech", "with": "{{event}}", "into": "state.out"}]
		},
		"root": {"id": "page"}})")) {
		intelligence::CallsOptions options;
		options.keys = std::make_shared<affresco::MemorySecretStore>();
		options.network = [server = server](affresco::Executor& runner) -> std::unique_ptr<network::Network> {
			return std::make_unique<FakeNetwork>(server, runner);
		};
		intelligence::registerCalls(screen, data.path, std::move(options));
		screen.build(*window);
	}

	/// Runs an action with an event.
	/// @param name The action.
	/// @param event Its event.
	/// @return state.out.
	json run(const std::string& name, const json& event = json::object()) {
		screen.runAction(name, window->root(), event.dump());
		window->render();
		return json::parse(screen.stateJson())["out"];
	}
};

} // namespace

TEST_CASE("intelligence speech: a server is kept, given back and removed, beside the providers") {
	SpeechSettings settings;
	CHECK(settings.run("speech")["baseUrl"] == "");
	intelligence::Settings before;
	before.provider = "claude-code";
	before.save(settings.data.path);

	CHECK(settings.run("save", {{"baseUrl", " http://127.0.0.1:8080/v1/ "}, {"model", "base"}})["baseUrl"] ==
	      "http://127.0.0.1:8080/v1");
	const intelligence::Settings kept = intelligence::Settings::load(settings.data.path);
	const affresco::speech::Server server = kept.speech.value_or(affresco::speech::Server{});
	CHECK(server.baseUrl == "http://127.0.0.1:8080/v1");
	CHECK(server.model == "base");
	CHECK(kept.provider == "claude-code");

	CHECK(settings.run("save", {{"baseUrl", "  "}})["baseUrl"] == "");
	CHECK_FALSE(intelligence::Settings::load(settings.data.path).speech);
}

TEST_CASE("intelligence speech: no server elsewhere is kept or asked") {
	SpeechSettings settings;
	for(const char* url : {"https://api.example.com/v1", "http://10.0.0.2/v1", "nonsense"}) {
		settings.run("save", {{"baseUrl", url}});
		CHECK_FALSE(json::parse(settings.screen.stateJson())["error"].get<std::string>().empty());
		CHECK_FALSE(intelligence::Settings::load(settings.data.path).speech);
		CHECK(settings.run("test", {{"baseUrl", url}})["ok"] == false);
	}
	const std::scoped_lock lock(settings.server->mutex);
	CHECK(settings.server->requests.empty());
}

TEST_CASE("intelligence speech: a test sends silence to the server shown, and says what is wrong") {
	SpeechSettings settings;
	const json form = {{"baseUrl", "http://127.0.0.1:8080/v1"}, {"model", ""}};
	settings.server->answer = [](const network::Request&) { return std::string(R"({"text": ""})"); };
	CHECK(settings.run("test", form)["ok"] == true);
	{
		const std::scoped_lock lock(settings.server->mutex);
		REQUIRE(settings.server->requests.size() == 1);
		CHECK(settings.server->requests[0].url == "http://127.0.0.1:8080/v1/audio/transcriptions");
		CHECK(settings.server->requests[0].body.find("RIFF") != std::string::npos);
	}
	settings.server->answer = [](const network::Request&) { return std::string("<html>"); };
	CHECK(settings.run("test", form)["ok"] == false);
	settings.server->answer = [](const network::Request&) {
		return network::Failure{"status", "status 404", 404, "File Not Found"};
	};
	CHECK(settings.run("test", form)["message"].get<std::string>().find("--inference-path") != std::string::npos);
	CHECK_FALSE(intelligence::Settings::load(settings.data.path).speech); // a test keeps nothing
}
