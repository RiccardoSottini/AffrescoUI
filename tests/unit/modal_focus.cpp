/// @file
/// @brief The focus of modal overlays (src/events/EventsFocus.cpp): a dialog opened from a dialog, both open at once
/// or one closing as the other opens in the same update, a focus scheduled inside one, and the focus given back.

#include "Headless.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <memory>
#include <string>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// @brief A screen on a headless window, laid out and settled.
struct Built {
	ManualClock clock;                        ///< The window's clock.
	std::unique_ptr<affresco::Window> window; ///< The window.
	affresco::Screen screen;                  ///< The screen.

	/// @brief Builds a screen.
	/// @param text The screen.
	explicit Built(const std::string& text)
	    : window(createHeadlessWindow(400, 300, clock)), screen(affresco::Screen::fromString(text)) {
		screen.build(*window);
		settle();
	}

	/// @brief Draws a frame, runs what waits for the next turn (a modal's focus), and draws again.
	void settle() {
		window->render();
		clock.advance(1.0);
		window->render();
	}

	/// @brief Presses and releases a key, then settles.
	/// @param key The key.
	void press(affresco::Key key) {
		window->routeKey({key, 0, affresco::Action::Press, affresco::Mods{0}});
		window->routeKey({key, 0, affresco::Action::Release, affresco::Mods{0}});
		settle();
	}

	/// @brief Reads a state key.
	/// @param key Its name.
	/// @return Its value.
	[[nodiscard]] json state(const char* key) const { return json::parse(screen.stateJson())[key]; }

	/// @brief The id of the focused panel.
	/// @return It, or "" if none has the focus.
	[[nodiscard]] std::string focusedId() const { return window->focusedPanel() ? window->focusedPanel()->id() : ""; }
};

/// @brief A modal overlay's node.
/// @param id Its id.
/// @param open The state path that opens it.
/// @param children Its children, as JSON.
/// @return The node, as JSON.
std::string dialog(const std::string& id, const std::string& open, const std::string& children) {
	return R"json({ "id": ")json" + id + R"json(", "width": 200, "height": 80, "type": "column",
		"overlay": { "placement": "center", "open": ")json" +
	       open + R"json(", "modal": true },
		"children": [)json" +
	       children + "] }";
}

/// @brief A screen of an opener and dialogs.
/// @param state The state, as JSON.
/// @param nodes The nodes after the opener, as JSON.
/// @return The screen.
std::string screenOf(const std::string& state, const std::string& nodes) {
	return R"json({ "format": "affrescoui-screen", "version": 2, "state": )json" + state + R"json(,
		"root": { "id": "root", "type": "column", "children": [
			{ "id": "opener", "height": 20, "focusable": true, "onClick": { "set": "state.first", "to": true } },
			)json" +
	       nodes + "] } }";
}

} // namespace

TEST_CASE("modal focus: a dialog opened over an open one takes the focus, and each gives it back as it closes") {
	Built built(screenOf(R"({ "first": false, "second": false })",
	                     dialog("first", "state.first",
	                            R"({ "id": "go", "height": 20, "focusable": true,
	                                 "onClick": { "set": "state.second", "to": true } },
	                               { "id": "closeFirst", "height": 20, "focusable": true,
	                                 "onClick": { "set": "state.first", "to": false } })") +
	                         "," +
	                         dialog("second", "state.second",
	                                R"({ "id": "inner", "height": 20, "focusable": true,
	                                     "onClick": { "set": "state.second", "to": false } })")));
	built.press(affresco::Key::Tab);
	REQUIRE(built.focusedId() == "opener");
	built.press(affresco::Key::Enter);
	REQUIRE(built.focusedId() == "go");
	built.press(affresco::Key::Enter);
	CHECK(built.state("second") == true);
	CHECK(built.focusedId() == "inner");
	built.press(affresco::Key::Tab); // Tab stays in the last opened
	CHECK(built.focusedId() == "inner");
	built.press(affresco::Key::Enter);
	CHECK(built.state("second") == false);
	CHECK(built.focusedId() == "go"); // given back inside the first
	built.press(affresco::Key::Tab);
	built.press(affresco::Key::Enter);
	CHECK(built.state("first") == false);
	CHECK(built.focusedId() == "opener");
}

TEST_CASE("modal focus: a dialog opened as another closes, with no focus step, takes the focus and gives it back to "
          "the first one's opener") {
	// "second" comes first, so it opens before "first" closes, in the same update
	Built built(
	    screenOf(R"({ "first": false, "second": false })", dialog("second", "state.second",
		                                                          R"({ "id": "one", "height": 20, "focusable": true,
	                                 "onClick": { "set": "state.second", "to": false } })") +
		                                                       "," +
		                                                       dialog("first", "state.first",
		                                                              R"({ "id": "go", "height": 20, "focusable": true,
	                                     "onClick": [{ "set": "state.first", "to": false },
	                                                 { "set": "state.second", "to": true }] })")));
	built.press(affresco::Key::Tab);
	built.press(affresco::Key::Enter);
	REQUIRE(built.focusedId() == "go");
	built.press(affresco::Key::Enter);
	CHECK(built.state("first") == false);
	CHECK(built.focusedId() == "one");
	built.press(affresco::Key::Enter);
	CHECK(built.state("second") == false);
	CHECK(built.focusedId() == "opener");
}

TEST_CASE("modal focus: a dialog inside a dialog, both opened in one update, has the focus") {
	Built built(screenOf(R"({ "first": false })",
	                     R"({ "id": "outer", "width": 300, "height": 200, "type": "column",
	                          "overlay": { "placement": "center", "open": "state.first", "modal": true },
	                          "children": [
	                            { "id": "outerButton", "height": 20, "focusable": true },
	                            )" +
	                         dialog("inner", "state.first",
	                                R"({ "id": "innerButton", "height": 20, "focusable": true,
	                                             "onClick": { "set": "state.first", "to": false } })") +
	                         "] }"));
	built.press(affresco::Key::Tab);
	REQUIRE(built.focusedId() == "opener");
	built.press(affresco::Key::Enter);
	CHECK(built.focusedId() == "innerButton");
	built.press(affresco::Key::Enter); // closes both
	CHECK(built.state("first") == false);
	CHECK(built.focusedId() == "opener");
}

TEST_CASE("modal focus: a focus step into a dialog it opens wins over the dialog's first node, and is given back") {
	Built built(R"json({ "format": "affrescoui-screen", "version": 2, "state": { "first": false },
		"root": { "id": "root", "type": "column", "children": [
			{ "id": "opener", "height": 20, "focusable": true,
			  "onClick": [{ "set": "state.first", "to": true }, { "focus": "#b" }] },
			)json" +
	            dialog("first", "state.first",
	                   R"({ "id": "a", "height": 20, "focusable": true },
	                               { "id": "b", "height": 20, "focusable": true,
	                                 "onClick": { "set": "state.first", "to": false } })") +
	            "] } }");
	built.press(affresco::Key::Tab);
	REQUIRE(built.focusedId() == "opener");
	built.press(affresco::Key::Enter);
	CHECK(built.focusedId() == "b");
	built.press(affresco::Key::Enter);
	CHECK(built.state("first") == false);
	CHECK(built.focusedId() == "opener");
}
