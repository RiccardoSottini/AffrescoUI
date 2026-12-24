/// @file
/// The seams of portals: Screen::openPortal() refuses a part that isn't there and says why, and opens one that is;
/// Cut out is Sculpt's, with no tool of its own, a second window asked for with WindowOptions shares the first one's
/// font, and the person's own input means what it meant (the checks now ask Engine::personPressing() and its two
/// neighbours).

#include "Headless.hpp"
#include "window/Toolboxing.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using affresco::Action;
using affresco::Mods;
using affresco::MouseButton;
using affresco::Tool;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// A screen with a card and two steps the person's own input gates, each from a click, from a timer the click sets,
/// and as an action the application runs: "paste" (their own press: Engine::personPressing()) and "fullscreen"
/// (anything they started, the application's own code included: Engine::personStarted()).
constexpr const char* cardScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"state": { "pasted": null },
	"actions": {
		"paste": [{ "paste": "text", "into": "state.pasted" }],
		"fill": [{ "fullscreen": true }]
	},
	"root": { "id": "root", "children": [{ "type": "column", "id": "main", "width": 200, "height": 300, "children": [
		{ "type": "panel", "id": "card", "width": 120, "height": 40 },
		{ "type": "label", "id": "paste", "text": "Paste", "width": 120, "height": 24, "onClick": [{ "run": "paste" }] },
		{ "type": "label", "id": "pasteLater", "text": "Later", "width": 120, "height": 24,
		  "onClick": [{ "after": 10, "do": [{ "run": "paste" }] }] },
		{ "type": "label", "id": "fill", "text": "Fill", "width": 120, "height": 24, "onClick": [{ "run": "fill" }] },
		{ "type": "label", "id": "fillLater", "text": "Later", "width": 120, "height": 24,
		  "onClick": [{ "after": 10, "do": [{ "run": "fill" }] }] }
	] }] }
})json";

/// The card screen in a headless window, with the errors its handlers report.
struct Cards {
	ManualClock clock;                                                                ///< The window's time.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock); ///< Outlives the screen.
	affresco::Screen screen = affresco::Screen::fromString(cardScreen);               ///< The screen.
	std::vector<std::string> errors;                                                  ///< What onError reported.

	Cards() {
		static_cast<void>(screen.onError([this](const std::string& message) { errors.push_back(message); }));
		screen.build(*window);
		settle();
	}

	/// Lets what an event deferred happen, timers included.
	void settle() {
		for(int i = 0; i < 3; ++i) {
			clock.advance(20.0);
			window->runDeferredTasks();
			window->render();
		}
	}

	/// Clicks a panel's middle, the person's own press.
	/// @param id The panel's id.
	void click(const std::string& id) {
		const affresco::Rect frame = screen.get(id).screenBounds();
		const affresco::Vec2 at{(frame.left + frame.right) / 2.0f, (frame.top + frame.bottom) / 2.0f};
		window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, at});
		window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, at});
		settle();
	}

	/// Whether the last error reported says something.
	/// @param text What it should contain.
	/// @return true if there is one and it does.
	[[nodiscard]] bool lastSays(const std::string& text) const {
		return !errors.empty() && errors.back().contains(text);
	}
};

} // namespace

TEST_CASE("portals: openPortal refuses a part that isn't there and opens one that is, and none is asked for") {
	Cards cards;
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> second = createHeadlessWindow(160, 90, clock);
	std::vector<affresco::format::PortalSpec> asked;
	static_cast<void>(
	    cards.screen.onPortalRequested([&](const affresco::format::PortalSpec& wanted) { asked.push_back(wanted); }));
	CHECK(cards.screen.portalError().empty());
	CHECK_FALSE(cards.screen.openPortal({"#nothere", nullptr, {120.0f, 40.0f}}, *second));
	CHECK(cards.screen.portalError().find("no part at #nothere") != std::string::npos);
	CHECK(cards.screen.portals().empty());
	const std::optional<affresco::format::PortalId> id =
	    cards.screen.openPortal({"#card", nullptr, {120.0f, 40.0f}}, *second);
	REQUIRE(id.has_value());
	CHECK(cards.screen.portalError().empty());
	REQUIRE(cards.screen.portals().size() == 1);
	CHECK(cards.screen.portals().front().spec.address == "#card");
	cards.screen.closePortal(id.value_or(0) + 1U); // no portal of that id: nothing happens
	CHECK(cards.screen.portals().size() == 1);
	cards.screen.closePortal(id.value_or(0));
	CHECK(cards.screen.portals().empty());
	CHECK(asked.empty()); // no step asks for one yet
}

TEST_CASE("portals: the Toolbox has no tool of its own for Cut out: it is Sculpt's, and no chord is on C") {
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock);
	for(const affresco::detail::ToolKind& kind : affresco::detail::toolKinds) CHECK(kind.key != affresco::Key::C);
	window->setTool(Tool::Sculpt);
	CHECK(window->tool() == Tool::Sculpt);
}

TEST_CASE("portals: the person's own input is what it was: a press, never a timer, and the host's code only starts") {
	Cards cards;
	const std::string notTheirs = "only on the person's own input";
	const std::string notStarted = "fills the display only from the person's own";

	// Their press reads the clipboard; a timer it set, or the application's own code, doesn't (personPressing())
	cards.click("paste");
	CHECK(cards.errors.empty());
	cards.click("pasteLater");
	CHECK(cards.lastSays(notTheirs));
	cards.errors.clear();
	cards.screen.runAction("paste", cards.screen.get("paste"));
	cards.settle();
	CHECK(cards.lastSays(notTheirs));

	// Their press fills the display, and so does the application's own code; a timer doesn't (personStarted())
	cards.errors.clear();
	cards.click("fillLater");
	CHECK(cards.lastSays(notStarted));
	cards.errors.clear();
	cards.click("fill");
	cards.screen.runAction("fill", cards.screen.get("fill"));
	cards.settle();
	CHECK(cards.errors.empty());
}

TEST_CASE("portals: a second window asked for with options shares the first one's font") {
	std::optional<affresco::Application> application;
	const affresco::Window* first = nullptr;
	try { // a runner without OpenGL 4.1 fails at the application or at its first window
		application.emplace(affresco::ApplicationOptions{nullptr, true});
		first = &application->createWindow("main", 200, 120);
	} catch(const std::exception& error) {
		MESSAGE("no OpenGL context (", error.what(), "): the window check is skipped");
		return;
	}
	const affresco::Window& main = *first;
	affresco::WindowOptions options;
	options.decorated = false;
	options.floating = true;
	options.position = affresco::Vec2{40.0f, 40.0f};
	options.focusOnShow = false;
	affresco::Window& portal = application->createWindow("portal", 160, 90, main, options);
	CHECK(portal.title() == "portal");
	CHECK(portal.width() == 160);
	CHECK(portal.defaultFont() == main.defaultFont());
	portal.setFrame(std::nullopt); // what the options do is tests/unit/window/window_options.cpp's
	CHECK(portal.frameBar() == nullptr);
}
