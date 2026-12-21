/// @file
/// The Toolbox's Pigments tool (host::Pigments): offered in every app, Mod+T then Mod+P points at a part, the chooser
/// by it (the materials, the current one marked, the Weight and Frost chips, the caption naming what a choice
/// reaches), one revision by the person per choice, None taking the material away, the Light chip on the window's
/// background, and Mod+Z undoing the latest choice.

#include "../../../apps/host/Pigments.hpp"
#include "../../../apps/host/Toolbox.hpp"
#include "window/Toolboxing.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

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

/// A screen with a filter menu, a column of cards a repeat makes, and room below them: the window's background.
constexpr std::string_view boardScreen = R"({
	"format": "affrescoui-screen", "version": 2,
	"state": { "cards": [ { "name": "One", "id": "a" }, { "name": "Two", "id": "b" }, { "name": "Three", "id": "c" } ] },
	"root": { "id": "root", "type": "column", "children": [
		{ "id": "filterMenu", "type": "label", "text": "Filter", "height": 24, "width": 120 },
		{ "id": "cards", "type": "column", "height": 80, "children": [
			{ "id": "card", "repeat": { "for": "card", "in": "state.cards", "key": "id" },
			  "type": "label", "text": "{{card.name}}", "height": 20, "width": 120 }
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

/// main's latest commit's message.
/// @param screen The screen.
/// @return It.
std::string lastMessage(const Screen& screen) { return screen.log().back().message; }

/// The Toolbox, its Pigments and the window of one app.
struct App {
	affresco::Application app{{nullptr, true}};                                  ///< A headless application.
	Screen screen = Screen::fromString(boardScreen, {});                         ///< The board.
	affresco::Window& window = screen.createWindow(app);                         ///< Its window.
	host::Pigments pigments{screen, window};                                     ///< The tool.
	host::Toolbox toolbox{screen, window, nullptr, nullptr, nullptr, &pigments}; ///< The strip's host side.

	/// Lays the window out.
	App() { window.render(); }

	/// Mod+T, Mod+P, then a click on a point: the chooser opens by the part there.
	/// @param at The point.
	void point(Vec2 at) {
		if(!window.toolboxOpen()) type(window, Key::T, command);
		REQUIRE(window.toolboxOpen());
		type(window, Key::P, command);
		REQUIRE(window.tool() == Tool::Pigments);
		REQUIRE(window.picking());
		click(window, at);
		window.render();
		REQUIRE(window.choosing());
		CHECK(window.tool() == Tool::Use); // the pick is over
	}
};

} // namespace

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// throws, failing the test

TEST_CASE("pigments tool: offered in every app with the host's Pigments, never without it") {
	affresco::Application app({nullptr, true});
	Screen screen = Screen::fromString(boardScreen, {});
	affresco::Window& window = screen.createWindow(app);
	{
		const host::Toolbox toolbox(screen, window, nullptr);
		CHECK_FALSE(window.toolOffered(Tool::Pigments));
	}
	host::Pigments pigments(screen, window);
	const host::Toolbox toolbox(screen, window, nullptr, nullptr, nullptr, &pigments);
	CHECK(window.toolOffered(Tool::Pigments)); // no assistant, no forms, no portals: offered all the same
	CHECK_FALSE(window.toolOffered(Tool::Ask));
	CHECK_FALSE(window.toolOffered(Tool::Forms));
}

TEST_CASE("pigments tool: the chooser offers None, the four materials and the app's own, the current one marked") {
	affresco::Application app({nullptr, true});
	std::string text(boardScreen);
	text.replace(
	    text.find(R"("state")"), 0,
	    R"("materials": { "ice": { "base": "glass" }, "slate": { "base": "matte", "about": "Dark stone" } }, )");
	const std::string menu = R"("id": "filterMenu",)";
	text.replace(text.find(menu), menu.size(), menu + R"( "material": { "use": "ice", "mass": 3 },)");
	Screen screen = Screen::fromString(text, {});
	affresco::Window& window = screen.createWindow(app);
	window.render();

	const host::PigmentsOffer offer = host::pigmentsOffer(screen, panelWithId(window, "filterMenu"), 315.0f);
	std::vector<std::string> labels;
	labels.reserve(offer.options.options.size());
	for(const affresco::ChooseOption& option : offer.options.options) labels.push_back(option.label);
	// The app's own follow the built-in four in the order its document declares them
	CHECK(labels == std::vector<std::string>{"None", "Glass", "Paper", "Metal", "Matte", "Ice", "Slate"});
	CHECK(offer.options.options[6].note == "Dark stone");
	CHECK(offer.options.selected == 5); // ice
	CHECK(offer.address == "#filterMenu");
	CHECK(offer.options.caption == "Only the filter menu");
	REQUIRE(offer.options.chips.size() == 2); // ice is glass: Frost too
	CHECK(offer.options.chips[0].label == "Weight");
	CHECK(offer.options.chips[0].choices.back() == "3"); // its own weight, kept unless the chip turns
	CHECK(offer.options.chips[0].selected == 5);
	CHECK(offer.options.chips[1].label == "Frost");
	CHECK(offer.options.chips[1].selected == 1); // frosted: what glass writes none as

	// Choosing it again as it is changes nothing; a heavier weight keeps its use
	CHECK_FALSE(host::pigmentsGesture(offer, ChooseResult{false, 5, {5, 1}}));
	CHECK_FALSE(host::pigmentsGesture(offer, ChooseResult{true, 1, {0, 0}}));
	const std::optional<affresco::Gesture> heavier = host::pigmentsGesture(offer, ChooseResult{false, 5, {4, 1}});
	REQUIRE(heavier);
	CHECK(heavier->kind == affresco::GestureKind::Material);
	CHECK(heavier->addresses == std::vector<std::string>{"#filterMenu"});
	CHECK(heavier->material == json{{"use", "ice"}, {"mass", 4}});
	const std::optional<affresco::Gesture> clear = host::pigmentsGesture(offer, ChooseResult{false, 5, {5, 0}});
	REQUIRE(clear);
	CHECK(clear->material == json{{"use", "ice"}, {"mass", 3}, {"blur", 8}});
	const std::optional<affresco::Gesture> paper = host::pigmentsGesture(offer, ChooseResult{false, 2, {0, 1}});
	REQUIRE(paper);
	CHECK(paper->material == "paper"); // another material: a name alone, its frost not carried over
	const std::optional<affresco::Gesture> none = host::pigmentsGesture(offer, ChooseResult{false, 0, {0, 1}});
	REQUIRE(none);
	CHECK(none->material.is_null());
}

TEST_CASE("pigments tool: a repeat's part names every item it reaches; the background offers the light alone") {
	affresco::Application app({nullptr, true});
	Screen screen = Screen::fromString(boardScreen, {});
	affresco::Window& window = screen.createWindow(app);
	window.render();
	const Panel* const cards = &panelWithId(window, "cards"); // a pointer: GCC 13 reads a reference as dangling
	REQUIRE(cards->children().size() == 3);
	const host::PigmentsOffer card = host::pigmentsOffer(screen, *cards->children()[1], 315.0f);
	CHECK(card.options.caption == "All 3 cards");
	CHECK(card.options.selected == 0);     // None
	CHECK(card.options.chips.size() == 1); // not glass: no Frost

	const host::PigmentsOffer light = host::pigmentsOffer(screen, window.root(), 90.0f);
	CHECK(light.light);
	REQUIRE(light.options.options.size() == 1);
	CHECK(light.options.options[0].label == "Light");
	REQUIRE(light.options.chips.size() == 1);
	CHECK(light.options.chips[0].choices == std::vector<std::string>{"Top left", "Top", "Top right", "Left", "Right"});
	CHECK(light.options.chips[0].selected == 4); // from the right now
	CHECK_FALSE(host::pigmentsGesture(light, ChooseResult{false, 0, {4}}));
	const std::optional<affresco::Gesture> top = host::pigmentsGesture(light, ChooseResult{false, 0, {1}});
	REQUIRE(top);
	CHECK(top->kind == affresco::GestureKind::Light);
	CHECK(top->lightAngle == 0.0);

	CHECK(host::pigmentsReach("the box", 2) == "All 2 boxes");
	CHECK(host::pigmentsReach("the menu", 1) == "Only the menu");
}

TEST_CASE("pigments tool: Mod+T, Mod+P, a part, a choice: one revision by the person; a chip's object; None") {
	App app;
	const std::size_t before = app.screen.log().size();
	app.point(centre(panelWithId(app.window, "filterMenu")));
	type(app.window, Key::Right); // None to Glass
	type(app.window, Key::Enter);
	CHECK_FALSE(app.window.choosing());
	REQUIRE(app.screen.log().size() == before + 1);
	CHECK(app.screen.log().back().author == "user");
	CHECK(lastMessage(app.screen) == "Pigments: made the filter menu glass");
	CHECK(filterMenu(app.screen)["material"] == "glass");

	app.point(centre(panelWithId(app.window, "filterMenu"))); // Glass marked; Weight and Frost
	type(app.window, Key::Tab);                               // the Weight chip
	type(app.window, Key::Right);                             // Light
	type(app.window, Key::Right);                             // Normal
	type(app.window, Key::Right);                             // Heavy
	type(app.window, Key::Tab);                               // the Frost chip, left as it is
	type(app.window, Key::Tab);                               // the options
	type(app.window, Key::Enter);
	REQUIRE(app.screen.log().size() == before + 2);
	CHECK(lastMessage(app.screen) == "Pigments: made the filter menu glass and heavy");
	CHECK(filterMenu(app.screen)["material"] == json{{"use", "glass"}, {"mass", 2}});

	app.point(centre(panelWithId(app.window, "filterMenu")));
	type(app.window, Key::Left); // Glass to None
	type(app.window, Key::Enter);
	REQUIRE(app.screen.log().size() == before + 3);
	CHECK(lastMessage(app.screen) == "Pigments: made the filter menu plain");
	CHECK_FALSE(filterMenu(app.screen).contains("material"));

	app.point(centre(panelWithId(app.window, "filterMenu"))); // closed: nothing
	type(app.window, Key::Escape);
	CHECK(app.screen.log().size() == before + 3);
}

TEST_CASE("pigments tool: a card's choice reaches the repeat's template; Mod+Z undoes the latest choice") {
	App app;
	const std::size_t before = app.screen.log().size();
	const Panel* const cards = &panelWithId(app.window, "cards"); // a pointer: GCC 13 reads a reference as dangling
	app.point(centre(*cards->children()[2]));
	type(app.window, Key::Right);
	type(app.window, Key::Right); // Paper
	type(app.window, Key::Enter);
	REQUIRE(app.screen.log().size() == before + 1);
	CHECK(lastMessage(app.screen) == "Pigments: made the card paper");
	const json card = app.screen.versions().document()["root"]["children"][1]["children"][0];
	CHECK(card["material"] == "paper");

	type(app.window, Key::Z, command);
	REQUIRE(app.screen.log().size() == before + 2);
	CHECK_FALSE(app.screen.versions().document()["root"]["children"][1]["children"][0].contains("material"));
	type(app.window, Key::Z, command); // nothing more of its own to undo
	CHECK(app.screen.log().size() == before + 2);
}

TEST_CASE("pigments tool: the background's Light chip sets the window's light, one revision") {
	App app;
	const std::size_t before = app.screen.log().size();
	app.point({390.0f, 290.0f});  // below the parts: the window's background
	type(app.window, Key::Tab);   // the Light chip, at Top left
	type(app.window, Key::Right); // Top
	type(app.window, Key::Tab);
	type(app.window, Key::Enter);
	REQUIRE(app.screen.log().size() == before + 1);
	CHECK(lastMessage(app.screen) == "Pigments: lit the window from the top");
	CHECK(app.screen.versions().document()["tokens"]["kit.lightAngle"] == 0);
}

// NOLINTEND(bugprone-unchecked-optional-access)
