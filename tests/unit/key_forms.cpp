/// @file
/// @brief The document's chords, normalised once (ChordForms, src/events/Shortcuts.hpp): a press normalises the "keys"
/// and "keyBindings" it reads only the first time, and a revision's new keys are seen at the next press.

#include "Headless.hpp"
#include "Shortcuts.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <string_view>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::format::ChordForms;

namespace {

constexpr int controlKey = 0x2; ///< GLFW_MOD_CONTROL.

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
		window->render();
	}

	/// @brief Presses and releases a key, then draws.
	/// @param key The key.
	/// @param mods The modifier keys held (GLFW_MOD_* bits).
	void press(affresco::Key key, int mods = 0) const {
		window->routeKey({key, 0, affresco::Action::Press, affresco::Mods{mods}});
		window->routeKey({key, 0, affresco::Action::Release, affresco::Mods{mods}});
		window->render();
	}

	/// @brief Reads state.n.
	/// @return It.
	[[nodiscard]] int n() const { return json::parse(screen.stateJson())["n"].get<int>(); }
};

/// @brief A screen whose "keys" are written in several ways.
constexpr std::string_view screenText = R"json({ "format": "affrescoui-screen", "version": 2, "state": { "n": 0 },
	"actions": { "add": [{ "increment": "state.n", "by": 1 }], "addTen": [{ "increment": "state.n", "by": 10 }] },
	"keys": { "Ctrl + S": "add", "ctrl+K  Ctrl+A": "addTen", "Shift+Ctrl+Z": "add", "F5": "add" },
	"root": { "id": "root" } })json";

} // namespace

TEST_CASE("key forms: a chord is normalised as normalizeChord() does it, once") {
	ChordForms forms;
	const std::uint64_t before = ChordForms::normalised();
	CHECK(forms.of("Ctrl+K  Ctrl + S") == affresco::format::normalizeChord("Ctrl+K  Ctrl + S"));
	CHECK(forms.of("Ctrl+K  Ctrl + S") == "ctrl+k ctrl+s");
	CHECK(forms.of("") == affresco::format::normalizeChord(""));
	CHECK(forms.of("alt") == "alt");
	CHECK(ChordForms::normalised() - before == 3);
}

TEST_CASE("key forms: past maxForms chords, the kept ones are forgotten and normalised again, still right") {
	ChordForms forms;
	const std::uint64_t before = ChordForms::normalised();
	for(std::size_t i = 0; i <= ChordForms::maxForms; ++i) (void)forms.of("ctrl+" + std::to_string(i));
	CHECK(ChordForms::normalised() - before == ChordForms::maxForms + 1U);
	CHECK(forms.of("ctrl+0") == "ctrl+0"); // forgotten when it was full
	CHECK(ChordForms::normalised() - before == ChordForms::maxForms + 2U);
	CHECK(forms.of("Ctrl+" + std::to_string(ChordForms::maxForms)) == "ctrl+" + std::to_string(ChordForms::maxForms));
}

TEST_CASE("key forms: a second press normalises none of the document's keys") {
	const Built built{std::string(screenText)};
	built.press(affresco::Key::S, controlKey);
	CHECK(built.n() == 1);
	const std::uint64_t first = ChordForms::normalised();
	built.press(affresco::Key::S, controlKey);
	built.press(affresco::Key::K, controlKey); // a chord's start, then its end
	built.press(affresco::Key::A, controlKey);
	built.press(affresco::Key::F5);
	CHECK(built.n() == 13);
	CHECK(ChordForms::normalised() == first);
}

TEST_CASE("key forms: a revision that changes the keys is seen at the next press") {
	Built built{std::string(screenText)};
	built.press(affresco::Key::S, controlKey);
	REQUIRE(built.n() == 1);
	std::string error;
	REQUIRE(built.screen.applyRevision(
	    json{{"author", "agent"}, {"set", {{"/keys", {{"CTRL + S", "addTen"}, {"Ctrl+Q", "add"}}}}}}.dump(), &error));
	built.window->render();
	built.press(affresco::Key::S, controlKey);
	CHECK(built.n() == 11);
	built.press(affresco::Key::Q, controlKey);
	CHECK(built.n() == 12);
	built.press(affresco::Key::F5); // gone
	CHECK(built.n() == 12);
}
