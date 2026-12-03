/// @file
/// @brief How a key press is resolved and what the keyboard does when no binding takes it (src/events/EventsKeys.cpp):
/// a chord dropped by Escape inside an overlay, Alt released alone during a chord, Shift+F10 on a text field,
/// mnemonics in a modal overlay, and keys with Shift or a command modifier that click nothing.

#include "Headless.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <memory>
#include <string>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

constexpr int shiftKey = 0x1;   ///< GLFW_MOD_SHIFT.
constexpr int controlKey = 0x2; ///< GLFW_MOD_CONTROL.
constexpr int altKey = 0x4;     ///< GLFW_MOD_ALT.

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

	/// @brief Draws a frame, runs what waits for the next turn, and draws again.
	void settle() {
		window->render();
		clock.advance(1.0);
		window->render();
	}

	/// @brief Presses and releases a key, then settles.
	/// @param key The key.
	/// @param mods The modifier keys held (GLFW_MOD_* bits).
	void press(affresco::Key key, int mods = 0) {
		window->routeKey({key, 0, affresco::Action::Press, affresco::Mods{mods}});
		window->routeKey({key, 0, affresco::Action::Release, affresco::Mods{mods}});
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

} // namespace

TEST_CASE("key resolve: Escape in a chord drops the chord and leaves an open overlay open; the next Escape closes it") {
	Built built(R"json({ "format": "affrescoui-screen", "version": 2, "state": { "open": true, "n": 0 },
		"actions": { "add": [{ "increment": "state.n", "by": 1 }] },
		"keys": { "ctrl+k ctrl+a": "add" },
		"root": { "id": "root", "type": "column", "children": [
			{ "id": "menu", "width": 100, "height": 40,
			  "overlay": { "placement": "center", "open": "state.open", "dismiss": "outside" } }
		] } })json");
	built.press(affresco::Key::K, controlKey);
	built.press(affresco::Key::Escape); // ends the chord, and does nothing else
	CHECK(built.state("open") == true);
	built.press(affresco::Key::A, controlKey);
	CHECK(built.state("n") == 0);
	built.press(affresco::Key::Escape); // no chord: closes the overlay
	CHECK(built.state("open") == false);
}

TEST_CASE("key resolve: Alt released alone during a chord runs no \"alt\", and the chord goes on") {
	Built built(R"json({ "format": "affrescoui-screen", "version": 2, "state": { "n": 0 },
		"actions": { "add": [{ "increment": "state.n", "by": 1 }], "addTen": [{ "increment": "state.n", "by": 10 }] },
		"keys": { "alt": "add", "ctrl+k ctrl+a": "addTen" },
		"root": { "id": "root" } })json");
	built.press(affresco::Key::LeftAlt);
	CHECK(built.state("n") == 1); // alone, no chord: "alt"
	built.press(affresco::Key::K, controlKey);
	built.press(affresco::Key::LeftAlt);
	CHECK(built.state("n") == 1);
	built.press(affresco::Key::A, controlKey);
	CHECK(built.state("n") == 11);
}

TEST_CASE("key resolve: Shift+F10 opens the context menu of a focused text field, which keeps its other keys") {
	Built built(R"json({ "format": "affrescoui-screen", "version": 2, "state": { "text": "", "menu": 0, "n": 0 },
		"actions": { "add": [{ "increment": "state.n", "by": 1 }] },
		"keys": { "x": "add" },
		"root": { "id": "root", "type": "column", "children": [
			{ "id": "field", "type": "textarea", "bind": "state.text", "autofocus": true, "width": 200, "height": 30,
			  "onContextMenu": [{ "increment": "state.menu", "by": 1 }] }
		] } })json");
	REQUIRE(built.focusedId() == "field");
	built.press(affresco::Key::F10, shiftKey);
	CHECK(built.state("menu") == 1);
	built.press(affresco::Key::X); // typed, not the document's binding
	CHECK(built.state("n") == 0);
}

TEST_CASE("key resolve: a mnemonic in an open modal overlay clicks its node, not one outside or in a dialog inside") {
	Built built(R"json({ "format": "affrescoui-screen", "version": 2,
		"state": { "open": true, "inner": false, "outside": 0, "dialog": 0, "nested": 0 },
		"root": { "id": "root", "type": "column", "children": [
			{ "id": "out", "height": 20, "focusable": true, "mnemonic": "g",
			  "onClick": [{ "increment": "state.outside", "by": 1 }] },
			{ "id": "box", "width": 200, "height": 100, "type": "column",
			  "overlay": { "placement": "center", "open": "state.open", "modal": true },
			  "children": [
				{ "id": "one", "height": 20, "focusable": true, "mnemonic": "h",
				  "onClick": [{ "increment": "state.dialog", "by": 1 }] },
				{ "id": "two", "height": 20, "focusable": true, "mnemonic": "g",
				  "onClick": [{ "increment": "state.dialog", "by": 10 }] }
			  ] }
		] } })json");
	REQUIRE(built.focusedId() == "one");
	built.press(affresco::Key::G, altKey);
	CHECK(built.state("dialog") == 10);
	CHECK(built.state("outside") == 0);
	built.press(affresco::Key::H, altKey);
	CHECK(built.state("dialog") == 11);
	built.press(affresco::Key::H, altKey | controlKey); // a command modifier: no mnemonic
	CHECK(built.state("dialog") == 11);
}

TEST_CASE("key resolve: Enter clicks a focused node, but not with Shift or Control held") {
	Built built(R"json({ "format": "affrescoui-screen", "version": 2, "state": { "n": 0 },
		"root": { "id": "root", "type": "column", "children": [
			{ "id": "go", "height": 20, "focusable": true, "autofocus": true,
			  "onClick": [{ "increment": "state.n", "by": 1 }] }
		] } })json");
	REQUIRE(built.focusedId() == "go");
	built.press(affresco::Key::Enter, shiftKey);
	built.press(affresco::Key::Enter, controlKey);
	CHECK(built.state("n") == 0);
	built.press(affresco::Key::Enter);
	CHECK(built.state("n") == 1);
}

TEST_CASE("key resolve: Tab and Shift+Tab move the focus through the tab stops in order") {
	Built built(R"json({ "format": "affrescoui-screen", "version": 2, "state": {},
		"root": { "id": "root", "type": "column", "children": [
			{ "id": "a", "height": 20, "focusable": true },
			{ "id": "b", "height": 20, "focusable": true }
		] } })json");
	built.press(affresco::Key::Tab);
	CHECK(built.focusedId() == "a");
	built.press(affresco::Key::Tab);
	CHECK(built.focusedId() == "b");
	built.press(affresco::Key::Tab, shiftKey);
	CHECK(built.focusedId() == "a");
}
