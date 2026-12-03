/// @file
/// @brief The word before the caret that an editor in a declared language reports as it types ("onType"'s
/// `event.word`, src/languages/LanguageEditorCommands.cpp): letters, digits, '_' and any character past ASCII by
/// default, or the language's "wordPattern".

#include "Headless.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <memory>
#include <string>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// @brief A screen with a focused editor in language "x", which pushes the word of each character typed.
struct Built {
	ManualClock clock;                        ///< The window's clock.
	std::unique_ptr<affresco::Window> window; ///< The window.
	affresco::Screen screen;                  ///< The screen.

	/// @brief Builds the screen.
	/// @param text The editor's text.
	/// @param language Language "x", as JSON.
	explicit Built(const std::string& text, const std::string& language = "{}")
	    : window(createHeadlessWindow(400, 300, clock)),
	      screen(affresco::Screen::fromString(
	          R"json({ "format": "affrescoui-screen", "version": 2, "languages": { "x": )json" + language +
	          R"json( }, "state": { "text": )json" + json(text).dump() + R"json(, "typed": [], "go": null },
	          "actions": { "go": [{ "set": "state.go", "to": "{{event.value}}" }] },
	          "root": { "id": "root", "children": [{ "id": "code", "type": "editor", "bind": "state.text",
	          "language": "x", "autofocus": true, "width": 380, "height": 200, "goTo": "{{state.go}}",
	          "onType": [{ "push": "state.typed", "value": "{{event.word}}" }] }] } })json")) {
		screen.build(*window);
		window->render();
	}

	/// @brief Puts the caret at a place.
	/// @param line Its line.
	/// @param column Its column, in characters.
	void goTo(std::size_t line, std::size_t column) {
		static double request = 0;
		screen.runAction("go", window->root(),
		                 json{{"value", {{"line", line}, {"column", column}, {"request", ++request}}}}.dump());
		window->render();
	}

	/// @brief Types one character.
	/// @param c The character.
	void type(char32_t c) const {
		window->routeChar({c});
		window->render();
	}

	/// @brief The words reported so far.
	/// @return They.
	[[nodiscard]] json typed() const { return json::parse(screen.stateJson())["typed"]; }
};

} // namespace

TEST_CASE("language word: by default, letters, digits, '_' and characters past ASCII, back to punctuation") {
	Built built("ab.cd\nfoo");
	built.goTo(0, 5);
	built.type(U'e'); // "ab.cde"
	built.type(U'é'); // é
	built.type(U'_');
	built.type(U'.');
	built.goTo(1, 0); // the line's start
	built.type(U'x');
	built.goTo(1, 1);
	built.type(U' ');
	CHECK(built.typed() == json{"cde", "cdeé", "cdeé_", "", "x", ""});
}

TEST_CASE("language word: by default, at most 256 characters, the last ones") {
	Built built(std::string(300, 'a'));
	built.goTo(0, 300);
	built.type(U'b');
	CHECK(built.typed() == json{std::string(255, 'a') + "b"});
}

TEST_CASE("language word: the language's wordPattern, its last match that ends at the caret") {
	Built built("x ab-c", R"json({ "wordPattern": "[a-z]+(-[a-z]+)*" })json");
	built.goTo(0, 6);
	built.type(U'd'); // "ab-cd"
	built.type(U'-'); // a match ends before the caret, none at it
	built.type(U'e'); // "ab-cd-e"
	built.type(U'!');
	built.goTo(0, 0);
	built.type(U'q'); // the line's start: "q"
	CHECK(built.typed() == json{"ab-cd", "", "ab-cd-e", "", "q"});
}

TEST_CASE("language word: a wordPattern that matches empty, or past ASCII, and a line longer than 256 characters") {
	Built empty("ab", R"json({ "wordPattern": "z*" })json");
	empty.goTo(0, 2);
	empty.type(U'z');
	empty.type(U'y');
	CHECK(empty.typed() == json{"z", ""});

	Built wide("caf", R"json({ "wordPattern": "[a-z\\x{e9}]+" })json");
	wide.goTo(0, 3);
	wide.type(U'é');
	CHECK(wide.typed() == json{"café"});

	Built longLine(std::string(300, 'a'), R"json({ "wordPattern": "a+" })json");
	longLine.goTo(0, 300);
	longLine.type(U'a');
	CHECK(longLine.typed() == json{std::string(256, 'a')});
}
