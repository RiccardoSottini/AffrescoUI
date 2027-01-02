/// @file
/// How much of a change the assistant shows (modules/ui/intelligence, `assistant.view` and `assistant.saveView`): one
/// choice for every app, kept beside the provider, which only the person's own press makes: never an action a timer, a
/// peer or an agent's reply runs.

#include "AgentHarness.hpp"
#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/intelligence/Intelligence.hpp>
#include <affresco/intelligence/Settings.hpp>

#include <doctest/doctest.h>

#include <memory>
#include <string>

using affresco::json;
using agentharness::DataFolder;
using agentharness::Harness;
namespace intelligence = affresco::intelligence;

namespace {

/// An app with the view's natives: a button for each choice, and an action a host or a peer could run.
struct ViewApp {
	affresco::detail::ManualClock clock;      ///< The window's clock.
	std::unique_ptr<affresco::Window> window; ///< A headless window.
	affresco::Screen screen;                  ///< The screen.

	/// Builds it.
	/// @param data The data folder.
	explicit ViewApp(const DataFolder& data)
	    : window(affresco::detail::createHeadlessWindow(400, 300, clock)),
	      screen(affresco::Screen::fromString(R"({"format": "affrescoui-screen", "version": 2,
		"state": {"out": null, "error": ""},
		"actions": {
			"read": [{"call": "assistant.view", "into": "state.out"}],
			"save": [{"call": "assistant.saveView", "with": {"view": "{{event.view}}"}, "into": "state.out",
			          "onError": [{"set": "state.error", "to": "{{error}}"}]}]
		},
		"root": {"id": "page", "children": [{"type": "column", "id": "choices", "width": 200, "height": 200, "gap": 10, "children": [
			{"id": "advanced", "type": "panel", "width": 100, "height": 40,
			 "onClick": [{"call": "assistant.saveView", "with": {"view": "advanced"}, "into": "state.out",
			              "onError": [{"set": "state.error", "to": "{{error}}"}]}]},
			{"id": "wrong", "type": "panel", "width": 100, "height": 40,
			 "onClick": [{"call": "assistant.saveView", "with": {"view": "expert"}, "into": "state.out",
			              "onError": [{"set": "state.error", "to": "{{error}}"}]}]}
		]}]}})")) {
		intelligence::registerAssistantView(screen, data.path);
		screen.build(*window);
	}

	/// The state.
	/// @return It.
	json state() const {
		window->render();
		return json::parse(screen.stateJson());
	}

	/// Runs an action as a host or a peer would: with no press of the person's.
	/// @param name The action.
	/// @param event Its event.
	/// @return The state after it.
	json run(const std::string& name, const json& event = json::object()) {
		screen.runAction(name, window->root(), event.dump());
		return state();
	}

	/// Clicks a part, as the person does.
	/// @param id The part.
	/// @return The state after it.
	json click(const char* id) {
		window->render();
		const affresco::Panel* panel = screen.find(id);
		REQUIRE(panel != nullptr);
		const affresco::Rect& bounds = panel->bounds();
		const affresco::Vec2 at{(bounds.left + bounds.right) / 2.0f, (bounds.top + bounds.bottom) / 2.0f};
		window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, {}, at});
		window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, {}, at});
		return state();
	}
};

} // namespace

TEST_CASE("assistant view: simple until the person chooses, then their choice in every app") {
	const DataFolder data;
	intelligence::Settings before;
	before.provider = "claude-code";
	before.model = "opus";
	before.save(data.path);

	ViewApp first(data);
	CHECK(first.run("read")["out"]["view"] == "simple");
	CHECK_FALSE(intelligence::Settings::load(data.path).view); // reading chooses nothing
	CHECK(first.click("advanced")["out"]["view"] == "advanced");

	const intelligence::Settings kept = intelligence::Settings::load(data.path);
	CHECK(kept.view == intelligence::AssistantView::Advanced);
	CHECK(kept.provider == "claude-code"); // beside the provider, which stays
	CHECK(kept.model == "opus");
	ViewApp second(data);
	CHECK(second.run("read")["out"]["view"] == "advanced");
}

TEST_CASE("assistant view: only the person's own press chooses it") {
	const DataFolder data;
	ViewApp app(data);
	const json refused = app.run("save", {{"view", "advanced"}});
	CHECK(refused["error"].get<std::string>().find("only the person's own click or key") != std::string::npos);
	CHECK_FALSE(intelligence::Settings::load(data.path).view);
}

TEST_CASE("assistant view: any other word is refused, and a file that holds one gives the default") {
	const DataFolder data;
	ViewApp app(data);
	const std::string error = app.click("wrong")["error"].get<std::string>();
	CAPTURE(error);
	CHECK(error.find("\"simple\" or \"advanced\"") != std::string::npos);
	CHECK_FALSE(intelligence::Settings::load(data.path).view);
	CHECK_FALSE(intelligence::Settings::fromJson({{"assistant", {{"view", "expert"}}}}).view);
	CHECK_FALSE(intelligence::Settings::fromJson({{"assistant", "advanced"}}).view);
	CHECK(intelligence::Settings::fromJson({{"assistant", {{"view", "simple"}}}}).view ==
	      intelligence::AssistantView::Simple);
}

TEST_CASE("assistant view: the agent writes in plain words for a request made in the simple view only") {
	Harness harness("claude-code", "haiku", 12,
	                [](intelligence::AgentOptions& options) { options.requestsPerMinute = 100; });
	harness.claudeAnswers = std::vector<std::string>(4, R"({"reply": "OK."})");
	constexpr const char* plain = "This person reviews your changes in words";
	harness.ask("Hi", nullptr, {{"view", "simple"}});
	CHECK(harness.claudeInputs[0].find(plain) != std::string::npos);
	for(const json& options : {json{{"view", "advanced"}}, json{{"view", 1}}, json::object()}) {
		harness.ask("Hi", nullptr, options);
		CHECK(harness.claudeInputs.back().find(plain) == std::string::npos);
	}
}
