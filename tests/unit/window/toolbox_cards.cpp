/// @file
/// The Toolbox's strip, stronger: the hover card on each button, the line of every chord (Mod+/), the corner mark that
/// names the chord that works once the app took Mod+T, its note, and dragging the strip to a place it keeps.

#include "Headless.hpp"
#include "window/Toolboxing.hpp"

#include <affresco/render/Accessibility.hpp>
#include <affresco/render/Font.hpp>
#include <affresco/render/Label.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using affresco::Action;
using affresco::Key;
using affresco::KeyEvent;
using affresco::Mods;
using affresco::MouseButton;
using affresco::Panel;
using affresco::Rect;
using affresco::Tool;
using affresco::Vec2;
using affresco::Window;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

constexpr int command = affresco::detail::commandModifier; ///< Mod: Cmd on macOS, Ctrl elsewhere.

/// A 400 by 300 headless window, its strip's moves kept.
struct Fixture {
	ManualClock clock;                                                      ///< The window's clock.
	std::unique_ptr<Window> window = createHeadlessWindow(400, 300, clock); ///< The window.
	std::vector<Vec2> moves;                                                ///< Each onToolboxMoved.

	/// Lays the window out.
	Fixture() {
		window->onToolboxMoved.connect([this](Vec2 place) { moves.push_back(place); });
		window->render();
	}

	/// Presses and lets go of a key.
	/// @param key The key.
	/// @param mods The modifiers.
	void type(Key key, int mods = 0) const {
		window->routeKey({key, 0, Action::Press, Mods{mods}});
		window->routeKey({key, 0, Action::Release, Mods{mods}});
	}

	/// The labels drawn above the tree, with their text.
	/// @return Their texts.
	[[nodiscard]] std::vector<std::string> overlayTexts() const {
		window->render();
		const affresco::detail::Frame frame = affresco::detail::takeFrame(*window);
		std::vector<std::string> texts;
		for(const Panel* panel : frame.overlays)
			if(const auto* label = dynamic_cast<const affresco::Label*>(panel)) texts.push_back(label->text());
		return texts;
	}

	/// The centre of the strip's button for a tool.
	/// @param name The tool's name.
	/// @return Its centre.
	[[nodiscard]] Vec2 centreOf(const std::string& name) const {
		window->render();
		const std::vector<Panel*> found = affresco::findByRole(*window->toolbox(), "radio", name);
		REQUIRE(found.size() == 1);
		const Rect frame = found.front()->frame();
		return {(frame.left + frame.right) / 2.0f, (frame.top + frame.bottom) / 2.0f};
	}
};

/// Whether one of some texts holds a piece.
/// @param texts The texts.
/// @param piece The piece.
/// @return true if one does.
bool anyHolds(const std::vector<std::string>& texts, const std::string& piece) {
	return std::ranges::any_of(texts, [&](const std::string& text) { return text.contains(piece); });
}

} // namespace

TEST_CASE("toolbox cards: the pointer over a tool's button shows its name, its chord and what it does") {
	Fixture f;
	f.window->setToolboxOpen(true);
	CHECK_FALSE(anyHolds(f.overlayTexts(), "while the strip is open"));
	f.window->routeMouseMove(f.centreOf("Sculpt"));
	const std::vector<std::string> texts = f.overlayTexts();
	CHECK(anyHolds(texts, "Sculpt · "));
	CHECK(anyHolds(texts, "S while the strip is open"));
	CHECK(anyHolds(texts, "one revision"));
	f.window->routeMouseMove({5.0f, 5.0f});
	CHECK_FALSE(anyHolds(f.overlayTexts(), "while the strip is open"));
}

TEST_CASE("toolbox cards: Mod+/ with the strip open shows every chord, and again hides it; closing drops it") {
	Fixture f;
	f.type(Key::Slash, command);
	CHECK_FALSE(f.window->toolboxOpen()); // closed: the app's
	f.window->setToolboxOpen(true);
	f.type(Key::Slash, command);
	const std::vector<std::string> texts = f.overlayTexts();
	CHECK(anyHolds(texts, "V Use · "));
	CHECK(anyHolds(texts, "Esc: back to Use"));
	CHECK_FALSE(anyHolds(texts, "Style")); // not offered
	f.type(Key::Slash, command);
	CHECK_FALSE(anyHolds(f.overlayTexts(), "Esc: back to Use"));
	f.type(Key::Slash, command);
	f.window->setToolboxOpen(false);
	f.window->setToolboxOpen(true);
	CHECK_FALSE(anyHolds(f.overlayTexts(), "Esc: back to Use"));
}

TEST_CASE("toolbox cards: once the app takes Mod+T, the corner mark names Mod+Shift+T and a click opens the strip") {
	Fixture f;
	CHECK(f.window->toolMark() == nullptr);
	f.window->onKey.connect([&f](const KeyEvent& event) {
		if(event.key == Key::T && !event.mods.shift()) f.window->takeKey();
	});
	f.type(Key::T, command);
	CHECK_FALSE(f.window->toolboxOpen());
	REQUIRE(f.window->toolMark() != nullptr);
	CHECK(f.window->toolMark()->accessibleLabel() == affresco::detail::chordOf("Shift+T").spoken + ": tools");
	f.window->render();
	f.window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, {395.0f, 295.0f}});
	f.window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, {395.0f, 295.0f}});
	CHECK(f.window->toolboxOpen());
	CHECK(f.window->toolMark() == nullptr); // the person found the chord: the mark has said what it had to
	f.window->setTool(Tool::Sculpt);        // a tool on: the mark says so, and Mod+T works again
	CHECK(f.window->toolMark()->accessibleLabel().starts_with("Sculpt is on."));
	f.window->setTool(Tool::Use);
	CHECK(f.window->toolMark() == nullptr);
}

TEST_CASE("toolbox cards: a note shows the corner mark with Use on, its hint reading it") {
	Fixture f;
	f.window->setToolNote("Compact form");
	REQUIRE(f.window->toolMark() != nullptr);
	CHECK(f.window->toolMark()->accessibleLabel() ==
	      "Compact form. " + affresco::detail::chordOf("T").spoken + ": tools");
	f.window->render();
	f.window->routeMouseMove({395.0f, 295.0f});
	CHECK(anyHolds(f.overlayTexts(), "Compact form · "));
	f.window->setToolNote({});
	CHECK(f.window->toolMark() == nullptr);
}

TEST_CASE("toolbox cards: dragging the strip moves it and says where; a drag chooses no tool") {
	Fixture f;
	f.window->setToolboxOpen(true);
	f.window->render();
	const Rect before = f.window->toolbox()->frame();
	const Vec2 from = f.centreOf("Sculpt");
	f.window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, from});
	f.window->routeMouseMove({from.x - 2.0f, from.y});
	f.window->render();
	CHECK(f.window->toolbox()->frame().left == doctest::Approx(before.left)); // not yet a drag
	f.window->routeMouseMove({from.x - 400.0f, from.y - 400.0f});
	f.window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, {from.x - 400.0f, from.y - 400.0f}});
	CHECK(f.window->tool() == Tool::Use);
	REQUIRE(f.moves.size() == 1);
	CHECK(f.moves.front().x == doctest::Approx(0.0f));
	CHECK(f.moves.front().y == doctest::Approx(0.0f));
	f.window->render();
	CHECK(f.window->toolbox()->frame().left == doctest::Approx(0.0f));
	CHECK(f.window->toolbox()->frame().top == doctest::Approx(0.0f));
	CHECK(f.window->toolboxPlace() == std::optional<Vec2>{Vec2{0.0f, 0.0f}});
}

TEST_CASE("toolbox cards: a place set keeps the strip's corner as the window resizes; none is the default") {
	Fixture f;
	f.window->setToolboxOpen(true);
	f.window->render();
	const Rect centred = f.window->toolbox()->frame();
	f.window->setToolboxPlace(Vec2{1.0f, 0.0f});
	f.window->render();
	const Rect right = f.window->toolbox()->frame();
	CHECK(right.right == doctest::Approx(400.0f));
	CHECK(right.top == doctest::Approx(0.0f));
	f.window->setToolboxPlace(std::nullopt);
	f.window->render();
	CHECK(f.window->toolbox()->frame().left == doctest::Approx(centred.left));
}

TEST_CASE("toolbox cards: in a short window, the cards under a strip put at the top stay inside it") {
	const ManualClock clock;
	const std::unique_ptr<Window> window = createHeadlessWindow(320, 90, clock);
	// A headless window has no font, and a card of no text has no height: give it one
	window->setDefaultFont(
	    affresco::Font::load(std::filesystem::path(AFFRESCOUI_FONTS_DIR) / "Roboto-Regular.ttf", 14.0f));
	window->setToolboxPlace(Vec2{0.5f, 0.0f});
	window->setToolboxOpen(true);
	window->render();
	const std::vector<Panel*> found = affresco::findByRole(*window->toolbox(), "radio", "Sculpt");
	REQUIRE(found.size() == 1);
	const Rect button = found.front()->frame();
	window->routeKey({Key::Slash, 0, Action::Press, Mods{command}});
	window->routeKey({Key::Slash, 0, Action::Release, Mods{command}});
	window->routeMouseMove({(button.left + button.right) / 2.0f, (button.top + button.bottom) / 2.0f});
	window->render();
	window->render(); // the cards are laid out once they show
	const affresco::detail::Frame frame = affresco::detail::takeFrame(*window);
	std::size_t cards = 0;
	for(const Panel* panel : frame.overlays) {
		const auto* label = dynamic_cast<const affresco::Label*>(panel);
		if(!label || !(label->text().contains("while the strip is open") || label->text().contains("Esc: back")))
			continue;
		++cards;
		CAPTURE(label->text());
		CHECK(label->frame().top >= 0.0f);
		CHECK(label->frame().bottom <= 90.0f);
	}
	CHECK(cards == 2U);
}

TEST_CASE("toolbox cards: a place that isn't finite puts the strip at the default") {
	Fixture f;
	f.window->setToolboxOpen(true);
	f.window->render();
	const Rect centred = f.window->toolbox()->frame();
	f.window->setToolboxPlace(Vec2{std::numeric_limits<float>::quiet_NaN(), 0.0f});
	CHECK(f.window->toolboxPlace() == std::nullopt);
	f.window->setToolboxPlace(Vec2{0.0f, std::numeric_limits<float>::infinity()});
	CHECK(f.window->toolboxPlace() == std::nullopt);
	f.window->render();
	CHECK(f.window->toolbox()->frame().left == doctest::Approx(centred.left));
	CHECK(f.window->toolbox()->frame().top == doctest::Approx(centred.top));
}
