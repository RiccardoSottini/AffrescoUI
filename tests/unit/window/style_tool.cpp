/// @file
/// The Toolbox's Style tool (host::Style): offered in every app, Mod+T then Mod+P points at a part, the chooser by it
/// (the Translucent and Elevation chips, Momentum for a part that can be dragged, each at the part's value now, the
/// caption naming what a choice reaches), one revision by the person per choice, and Mod+Z undoing the latest one.

#include "../../../apps/host/Style.hpp"
#include "../../../apps/host/Toolbox.hpp"
#include "window/Toolboxing.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using affresco::Action;
using affresco::ChooseResult;
using affresco::json;
using affresco::Key;
using affresco::Mods;
using affresco::Panel;
using affresco::Screen;
using affresco::Tool;
using affresco::Vec2;

namespace {

constexpr int command = affresco::detail::commandModifier; ///< Mod: Cmd on macOS, Ctrl elsewhere.
constexpr int shift = 0x0001;                              ///< Shift.

/// A screen with a filter menu of a colour of its own, a column of cards a repeat makes that can be dragged, and room
/// below them: the window's background.
constexpr std::string_view boardScreen = R"({
	"format": "affrescoui-screen", "version": 2,
	"state": { "cards": [ { "name": "One", "id": "a" }, { "name": "Two", "id": "b" }, { "name": "Three", "id": "c" } ] },
	"root": { "id": "root", "type": "column", "children": [
		{ "id": "filterMenu", "type": "label", "text": "Filter", "height": 24, "width": 120, "color": "#336699" },
		{ "id": "cards", "type": "column", "height": 80, "children": [
			{ "id": "card", "repeat": { "for": "card", "in": "state.cards", "key": "id" },
			  "type": "label", "text": "{{card.name}}", "height": 20, "width": 120, "drag": { "data": "card" } }
		] }
	] }
})";

/// Presses and lets go of a key.
/// @param window The window.
/// @param key The key.
/// @param mods The modifiers.
void type(affresco::Window& window, Key key, int mods = 0) {
	window.routeKey({key, 0, Action::Press, Mods{mods}});
	window.routeKey({key, 0, Action::Release, Mods{mods}});
}

/// Clicks a point of the window.
/// @param window The window.
/// @param at The point.
void click(affresco::Window& window, Vec2 at) {
	window.routeMouseMove(at);
	window.routeMouseButton({affresco::MouseButton::Left, Action::Press, Mods{}, at});
	window.routeMouseButton({affresco::MouseButton::Left, Action::Release, Mods{}, at});
}

/// The middle of a panel, in window units.
/// @param panel The panel.
/// @return The point.
Vec2 centre(const Panel& panel) {
	const affresco::Rect bounds = panel.screenBounds();
	return {(bounds.left + bounds.right) / 2.0f, (bounds.top + bounds.bottom) / 2.0f};
}

/// A panel of the window by its id, which the test needs.
/// @param window The window.
/// @param id The id.
/// @return The panel.
Panel& panelWithId(affresco::Window& window, const std::string& id) {
	Panel* panel = window.root().findById(id);
	REQUIRE(panel != nullptr);
	return *panel;
}

/// The filter menu's node as the document holds it now.
/// @param screen The screen.
/// @return The node.
json filterMenu(Screen& screen) { return screen.versions().document()["root"]["children"][0]; }

/// The card template's node as the document holds it now.
/// @param screen The screen.
/// @return The node.
json cardNode(Screen& screen) { return screen.versions().document()["root"]["children"][1]["children"][0]; }

/// main's latest commit's message.
/// @param screen The screen.
/// @return It.
std::string lastMessage(const Screen& screen) { return screen.log().back().message; }

/// The labels of a chip's choices.
/// @param offer The offer.
/// @param chip The chip's place.
/// @return Its choices.
std::vector<std::string> choicesOf(const host::StyleOffer& offer, std::size_t chip) {
	return offer.options.chips[chip].choices;
}

/// The Toolbox, its Style tool and the window of one app.
struct App {
	affresco::Application app{{nullptr, true}};                               ///< A headless application.
	Screen screen = Screen::fromString(boardScreen, {});                      ///< The board.
	affresco::Window& window = screen.createWindow(app);                      ///< Its window.
	host::Style style{screen, window};                                        ///< The tool.
	host::Toolbox toolbox{screen, window, nullptr, nullptr, nullptr, &style}; ///< The strip's host side.

	/// Lays the window out.
	App() { window.render(); }

	/// Mod+T, Mod+P, then a click on a point: the chooser opens by the part there.
	/// @param at The point.
	void point(Vec2 at) {
		if(!window.toolboxOpen()) type(window, Key::T, command);
		REQUIRE(window.toolboxOpen());
		type(window, Key::P, command);
		REQUIRE(window.tool() == Tool::Style);
		REQUIRE(window.picking());
		click(window, at);
		window.render();
		REQUIRE(window.choosing());
		CHECK(window.tool() == Tool::Use); // the pick is over
	}
};

/// Every name and description a panel's accessibility tree speaks, joined.
/// @param panel The panel.
/// @return The words.
std::string spoken(Panel& panel) {
	std::string words;
	const auto walk = [&](const auto& self, const affresco::AccessibleNode& node) -> void {
		words.append(node.name).append(" ").append(node.description).append(" ");
		for(const affresco::AccessibleNode& child : node.children) self(self, child);
	};
	walk(walk, affresco::accessibilityTree(panel));
	return words;
}

} // namespace

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// throws, failing the test

TEST_CASE("style tool: offered in every app with the host's Style tool, never without it") {
	affresco::Application app({nullptr, true});
	Screen screen = Screen::fromString(boardScreen, {});
	affresco::Window& window = screen.createWindow(app);
	{
		const host::Toolbox toolbox(screen, window, nullptr);
		CHECK_FALSE(window.toolOffered(Tool::Style));
	}
	host::Style style(screen, window);
	const host::Toolbox toolbox(screen, window, nullptr, nullptr, nullptr, &style);
	CHECK(window.toolOffered(Tool::Style)); // no assistant, no forms, no portals: offered all the same
	CHECK_FALSE(window.toolOffered(Tool::Ask));
	CHECK_FALSE(window.toolOffered(Tool::Forms));
}

TEST_CASE("style tool: the chooser's chips start at the part's values; Momentum only for a part that drags") {
	affresco::Application app({nullptr, true});
	std::string text(boardScreen);
	const std::string menu = R"("id": "filterMenu",)";
	text.replace(text.find(menu), menu.size(),
	             menu + R"( "backdrop": { "blur": 20, "saturation": 1.4 }, "elevation": 5,)");
	Screen screen = Screen::fromString(text, {});
	affresco::Window& window = screen.createWindow(app);
	window.render();

	const host::StyleOffer offer = host::styleOffer(screen, panelWithId(window, "filterMenu"));
	REQUIRE(offer.options.options.size() == 2);
	CHECK(offer.options.options[0].label == "Apply");
	CHECK(offer.options.options[host::resetOption].label == "Reset");
	CHECK(offer.address == "#filterMenu");
	CHECK(offer.options.caption == "Only the filter menu");
	// It can't be dragged: no Momentum; a label: Corners, Padding and Opacity; the screen has no fonts or tokens
	REQUIRE(offer.options.chips.size() == 5);
	CHECK_FALSE(offer.momentumChip.has_value());
	CHECK(offer.options.chips[host::translucentChip].label == "Translucent");
	CHECK(choicesOf(offer, host::translucentChip) == std::vector<std::string>{"Off", "Light", "Medium", "Strong"});
	CHECK(offer.options.chips[host::translucentChip].selected == 2); // Medium, 20
	CHECK(offer.options.chips[host::elevationChip].label == "Elevation");
	// Its own elevation, not one of the chip's, is added so that it stays while the chip isn't turned
	CHECK(choicesOf(offer, host::elevationChip) == std::vector<std::string>{"None", "Low", "Medium", "High", "5"});
	CHECK(offer.options.chips[host::elevationChip].selected == 4);

	// Applying it as it is changes nothing; closing it changes nothing
	CHECK_FALSE(host::styleGesture(offer, ChooseResult{false, 0, {2, 4, 0, 0, 0}}));
	CHECK_FALSE(host::styleGesture(offer, ChooseResult{true, 0, {3, 1, 0, 0, 0}}));
	const std::optional<affresco::Gesture> stronger =
	    host::styleGesture(offer, ChooseResult{false, 0, {3, 4, 0, 0, 0}});
	REQUIRE(stronger);
	CHECK(stronger->kind == affresco::GestureKind::Style);
	CHECK(stronger->addresses == std::vector<std::string>{"#filterMenu"});
	CHECK(stronger->style.backdrop == json{{"blur", 36}});
	CHECK_FALSE(stronger->style.elevation.has_value()); // a chip not turned stays as written
	CHECK_FALSE(stronger->style.momentum.has_value());
	const std::optional<affresco::Gesture> off = host::styleGesture(offer, ChooseResult{false, 0, {0, 1, 0, 0, 0}});
	REQUIRE(off);
	REQUIRE(off->style.backdrop.has_value());
	CHECK(off->style.backdrop->is_null()); // Off takes the backdrop away
	CHECK(off->style.elevation == 2.0);

	// Corners Medium and Opacity 50%: the keys the chips turned; Reset whatever the chips say
	REQUIRE(offer.keyChips.size() == 3);
	CHECK(offer.options.chips[offer.keyChips[0].chip].label == "Corners");
	CHECK(choicesOf(offer, offer.keyChips[0].chip) ==
	      std::vector<std::string>{"None", "Small", "Medium", "Large", "Round"});
	const std::optional<affresco::Gesture> keyed = host::styleGesture(offer, ChooseResult{false, 0, {2, 4, 2, 0, 2}});
	REQUIRE(keyed);
	CHECK(keyed->style.keys == std::map<std::string, json>{{"radius", 8}, {"opacity", 0.5}});
	CHECK_FALSE(keyed->style.backdrop.has_value());
	const std::optional<affresco::Gesture> reset =
	    host::styleGesture(offer, ChooseResult{false, host::resetOption, {2, 4, 2, 0, 2}});
	REQUIRE(reset);
	CHECK(reset->style.reset);
	CHECK(reset->style.keys.empty());
}

TEST_CASE("style tool: a repeat's part names every item it reaches, and drags: Momentum is offered") {
	affresco::Application app({nullptr, true});
	Screen screen = Screen::fromString(boardScreen, {});
	affresco::Window& window = screen.createWindow(app);
	window.render();
	const Panel* const cards = &panelWithId(window, "cards"); // a pointer: GCC 13 reads a reference as dangling
	REQUIRE(cards->children().size() == 3);
	const host::StyleOffer card = host::styleOffer(screen, *cards->children()[1]);
	CHECK(card.options.caption == "All 3 cards");
	REQUIRE(card.options.chips.size() == 6); // Momentum third, then Corners, Padding and Opacity
	REQUIRE(card.momentumChip == std::optional<std::size_t>{2});
	CHECK(card.options.chips[2].label == "Momentum");
	CHECK(choicesOf(card, 2) == std::vector<std::string>{"Off", "Smooth", "Gentle", "Snappy", "Bouncy"});
	CHECK(card.options.chips[2].selected == 0);
	const std::optional<affresco::Gesture> gentle =
	    host::styleGesture(card, ChooseResult{false, 0, {0, 0, 2, 0, 0, 0}});
	REQUIRE(gentle);
	CHECK(gentle->style.momentum == std::optional<std::string>{"gentle"});

	CHECK(host::styleReach("the box", 2) == "All 2 boxes");
	CHECK(host::styleReach("the cards", 4) == "All 4 cards"); // named in the plural already
	CHECK(host::styleReach("the class", 2) == "All 2 classes");
	CHECK(host::styleReach("the menu", 1) == "Only the menu");
}

TEST_CASE("style tool: Mod+T, Mod+P, a part, a choice: one revision by the person, both chips in it") {
	App app;
	const std::size_t before = app.screen.log().size();
	app.point(centre(panelWithId(app.window, "filterMenu")));
	type(app.window, Key::Tab);        // the Translucent chip
	type(app.window, Key::Right);      // Light
	type(app.window, Key::Tab);        // the Elevation chip
	type(app.window, Key::Right);      // Low
	type(app.window, Key::Right);      // Medium
	type(app.window, Key::Tab, shift); // the Translucent chip
	type(app.window, Key::Tab, shift); // the options: Apply
	type(app.window, Key::Enter);
	CHECK_FALSE(app.window.choosing());
	REQUIRE(app.screen.log().size() == before + 1);
	CHECK(app.screen.log().back().author == "user");
	CHECK(lastMessage(app.screen) == "Style: made filterMenu translucent and raised filterMenu to 8");
	CHECK(filterMenu(app.screen)["backdrop"] == json{{"blur", 8}});
	CHECK(filterMenu(app.screen)["color"] == "#336699cc"); // see-through, so what is behind shows
	CHECK(filterMenu(app.screen)["elevation"] == 8);

	app.point(centre(panelWithId(app.window, "filterMenu"))); // Light and Medium marked now
	type(app.window, Key::Tab);
	type(app.window, Key::Left); // Off
	type(app.window, Key::Tab, shift);
	type(app.window, Key::Enter);
	REQUIRE(app.screen.log().size() == before + 2);
	CHECK(lastMessage(app.screen) == "Style: made filterMenu opaque");
	CHECK_FALSE(filterMenu(app.screen).contains("backdrop"));
	CHECK(filterMenu(app.screen)["color"] == "#336699");
	CHECK(filterMenu(app.screen)["elevation"] == 8);

	app.point(centre(panelWithId(app.window, "filterMenu"))); // closed: nothing
	type(app.window, Key::Escape);
	CHECK(app.screen.log().size() == before + 2);
}

TEST_CASE("style tool: a card's momentum reaches the repeat's template; Mod+Z undoes the latest choice") {
	App app;
	const std::size_t before = app.screen.log().size();
	const Panel* const cards = &panelWithId(app.window, "cards"); // a pointer: GCC 13 reads a reference as dangling
	app.point(centre(*cards->children()[2]));
	for(int chip = 0; chip < 3; ++chip) type(app.window, Key::Tab);        // the third chip: Momentum
	type(app.window, Key::Right);                                          // Smooth
	type(app.window, Key::Right);                                          // Gentle
	for(int chip = 0; chip < 3; ++chip) type(app.window, Key::Tab, shift); // back to the options
	type(app.window, Key::Enter);
	REQUIRE(app.screen.log().size() == before + 1);
	CHECK(lastMessage(app.screen) == "Style: gave card gentle momentum");
	CHECK(cardNode(app.screen)["drag"] == json{{"data", "card"}, {"momentum", true}, {"spring", "gentle"}});
	REQUIRE(cards->children().size() == 3);
	CHECK(cards->children()[0]->momentum() != nullptr); // every card the repeat builds

	type(app.window, Key::Z, command);
	REQUIRE(app.screen.log().size() == before + 2);
	CHECK(cardNode(app.screen)["drag"] == json{{"data", "card"}});
	type(app.window, Key::Z, command); // nothing more of its own to undo
	CHECK(app.screen.log().size() == before + 2);
}

TEST_CASE("style tool: the window's background is no part: the pick offers nothing there") {
	App app;
	const std::size_t before = app.screen.log().size();
	type(app.window, Key::T, command);
	type(app.window, Key::P, command);
	REQUIRE(app.window.picking());
	click(app.window, {390.0f, 290.0f}); // below the parts: the window's background
	app.window.render();
	CHECK_FALSE(app.window.choosing());
	CHECK(app.screen.log().size() == before);
}

TEST_CASE("style tool: Apply with no chip turned says so, by the part, and changes nothing") {
	App app;
	const std::size_t before = app.screen.log().size();
	app.point(centre(panelWithId(app.window, "filterMenu")));
	type(app.window, Key::Enter);   // Apply, every chip as it opened
	REQUIRE(app.window.choosing()); // the note
	app.window.render();
	CHECK(spoken(*app.window.chooser()).contains("Nothing changed: turn a chip first, then Apply."));
	CHECK(app.screen.log().size() == before);
	type(app.window, Key::Enter); // OK
	CHECK_FALSE(app.window.choosing());
}

TEST_CASE("style tool: a part with text offers the screen's fonts and colour tokens; Reset takes its style off") {
	affresco::Application application({nullptr, true});
	std::string text(boardScreen);
	const std::string font = (std::filesystem::path(AFFRESCOUI_FONTS_DIR) / "Roboto-Regular.ttf").generic_string();
	text.insert(text.find(R"("state")"), R"("colors": { "accent": "#ff5500", "ink": "#111111" },
		"tokens": { "color.text": "@ink", "color.muted": "#777777" },
		"fonts": {
		"default": { "file": ")" + font + R"(", "size": 13 }, "small": { "file": ")" +
	                                         font + R"(", "size": 11 } },
		)");
	Screen screen = Screen::fromString(text, {});
	affresco::Window& window = screen.createWindow(application);
	window.render();
	const host::StyleOffer offer = host::styleOffer(screen, panelWithId(window, "filterMenu"));
	REQUIRE(offer.keyChips.size() == 5); // Corners, Padding, Opacity, Text size, Text colour
	CHECK(choicesOf(offer, offer.keyChips[3].chip) == std::vector<std::string>{"Default", "Small 11"});
	CHECK(choicesOf(offer, offer.keyChips[4].chip) ==
	      std::vector<std::string>{"Default", "Text", "Muted", "Accent", "Ink"}); // the theme's colour tokens first
	std::vector<std::size_t> chips = offer.shownChoices;
	chips[offer.keyChips[3].chip] = 1;
	chips[offer.keyChips[4].chip] = 4; // Ink
	const std::optional<affresco::Gesture> gesture = host::styleGesture(offer, ChooseResult{false, 0, chips});
	REQUIRE(gesture);
	const affresco::SculptResult result = screen.sculpt(*gesture);
	INFO(result.reason);
	REQUIRE(result.outcome == affresco::SculptOutcome::Landed);
	CHECK(screen.log().back().message ==
	      "Style: set filterMenu's font to small and set filterMenu's text colour to @ink");
	CHECK(filterMenu(screen)["textColor"] == "@ink");
	const std::optional<affresco::Gesture> reset =
	    host::styleGesture(offer, ChooseResult{false, host::resetOption, offer.shownChoices});
	REQUIRE(reset);
	REQUIRE(screen.sculpt(*reset).outcome == affresco::SculptOutcome::Landed);
	CHECK_FALSE(filterMenu(screen).contains("font"));
	CHECK_FALSE(filterMenu(screen).contains("textColor"));
	CHECK(filterMenu(screen)["color"] == "#336699"); // not a key Style sets: kept
}

// NOLINTEND(bugprone-unchecked-optional-access)
