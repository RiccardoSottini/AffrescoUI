/// @file
/// Window::choose(): options offered by a part of the window, in a mode the window owns, the screen hearing no
/// input meanwhile; its keys and clicks, what ends it, what it draws and tells a screen reader; and Window::showMark(),
/// the small mark that leads to it.

#include "Headless.hpp"
#include "window/Choosing.hpp"

#include <affresco/render/Accessibility.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using affresco::AccessibleNode;
using affresco::Action;
using affresco::AreaMark;
using affresco::ChooseOptions;
using affresco::ChooseResult;
using affresco::Confirmation;
using affresco::Key;
using affresco::KeyEvent;
using affresco::Mods;
using affresco::MouseButton;
using affresco::MouseButtonEvent;
using affresco::Panel;
using affresco::px;
using affresco::Rect;
using affresco::Vec2;
using affresco::Window;
using affresco::detail::ChooseStrip;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

constexpr int shiftKey = 0x0001; ///< Mods::shift()'s bit.

/// A 400 by 300 headless window holding a list (a panel from 20,20 to 220,120): the list and the window count what
/// they hear.
struct Fixture {
	ManualClock clock;                                                      ///< The window's clock.
	std::unique_ptr<Window> window = createHeadlessWindow(400, 300, clock); ///< The window.
	Panel* list = &window->root().add<Panel>();                             ///< The list.
	int heard = 0;                                                          ///< Input any panel heard.
	int windowSignals = 0;             ///< The window's onKey, onChar, onMouseMove, onMouseButton and onScroll.
	std::vector<ChooseResult> results; ///< What each choice's callback got.

	/// Builds the tree and lays it out.
	Fixture() {
		list->setPosition(px(20.0f), px(20.0f));
		list->setSize(px(200.0f), px(100.0f));
		list->onMouseButton.connect([this](const MouseButtonEvent&) { ++heard; });
		list->onKey.connect([this](const KeyEvent&) { ++heard; });
		list->onMouseMove.connect([this](const affresco::MouseMoveEvent&) { ++heard; });
		window->onKey.connect([this](const KeyEvent&) { ++windowSignals; });
		window->onChar.connect([this](const affresco::CharEvent&) { ++windowSignals; });
		window->onMouseMove.connect([this](const affresco::MouseMoveEvent&) { ++windowSignals; });
		window->onMouseButton.connect([this](const MouseButtonEvent&) { ++windowSignals; });
		window->onScroll.connect([this](const affresco::ScrollEvent&) { ++windowSignals; });
		window->render();
	}

	/// Opens a choice over the list: three options (the second chosen) and two chips.
	/// @return Its id.
	std::uint64_t open() {
		ChooseOptions options;
		options.area = Rect{20.0f, 20.0f, 220.0f, 120.0f};
		options.options = {{"original", "Original", "list"}, {"table", "Table", "table"}, {"board", "Board", ""}};
		options.selected = 1;
		options.chips = {{"date", "Date", {"due", "created"}, 0}, {"title", "Title", {"name", "note", "tag"}, 2}};
		options.caption = "Show this list as";
		return window->choose(std::move(options),
		                      [this](ChooseResult result) { results.push_back(std::move(result)); });
	}

	/// Presses and lets go of a key.
	/// @param key The key.
	/// @param mods The modifiers.
	void type(Key key, int mods = 0) const {
		window->routeKey({key, 0, Action::Press, Mods{mods}});
		window->routeKey({key, 0, Action::Release, Mods{mods}});
	}

	/// Presses and lets go of the left button at a point.
	/// @param at The point.
	void click(Vec2 at) const {
		window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, at});
		window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, at});
	}

	/// Whether a panel is in what is drawn above the tree.
	/// @param panel The panel.
	/// @return true if it is.
	[[nodiscard]] bool drawn(const Panel* panel) const {
		const affresco::detail::Frame frame = affresco::detail::takeFrame(*window);
		return panel && std::ranges::find(frame.overlays, panel) != frame.overlays.end();
	}

	/// The elements of the choice's accessibility tree with a role, laid out first.
	/// @param role The role.
	/// @return Them, in tree order.
	[[nodiscard]] std::vector<AccessibleNode> nodes(const std::string& role) const {
		std::vector<AccessibleNode> found;
		const auto walk = [&](const auto& self, const AccessibleNode& node) -> void {
			if(node.role == role) found.push_back(node);
			for(const AccessibleNode& child : node.children) self(self, child);
		};
		window->render(); // what is shown is known once laid out
		REQUIRE(window->chooser() != nullptr);
		walk(walk, affresco::accessibilityTree(*window->chooser()));
		return found;
	}

	/// The centre of the panel of the choice with a role and a name.
	/// @param role The role.
	/// @param name The name.
	/// @return Its centre, laid out.
	[[nodiscard]] Vec2 centreOf(const std::string& role, const std::string& name) const {
		window->render();
		const std::vector<Panel*> found = affresco::findByRole(*window->chooser(), role, name);
		REQUIRE(found.size() == 1);
		const Rect frame = found.front()->frame();
		return {(frame.left + frame.right) / 2.0f, (frame.top + frame.bottom) / 2.0f};
	}
};

} // namespace

TEST_CASE("choose: it draws a highlight over the area and the strip under it, above the tree") {
	Fixture f;
	CHECK(f.open() != 0);
	CHECK(f.window->choosing());
	REQUIRE(f.drawn(f.window->chooser()));
	const auto& layer = dynamic_cast<const ChooseStrip&>(*f.window->chooser());
	CHECK(layer.highlight().frame().left == doctest::Approx(20.0f));
	CHECK(layer.highlight().frame().bottom == doctest::Approx(120.0f));
	CHECK(layer.strip().frame().top >= 120.0f); // under the area: there is room
	CHECK(layer.strip().frame().left == doctest::Approx(20.0f));
}

TEST_CASE("choose: the strip goes above the area where there is no room under it") {
	Fixture f;
	ChooseOptions options;
	options.area = Rect{20.0f, 200.0f, 220.0f, 296.0f};
	options.options = {{"original", "Original", ""}};
	f.window->choose(options, nullptr);
	f.window->render();
	const auto& layer = dynamic_cast<const ChooseStrip&>(*f.window->chooser());
	CHECK(layer.strip().frame().bottom <= 200.0f);
}

TEST_CASE("choose: every option and chip is in the accessibility tree, with its role and state") {
	Fixture f;
	f.open();
	CHECK(f.nodes("toolbar").size() == 1);
	CHECK(f.nodes("listbox").size() == 1);
	const std::vector<AccessibleNode> options = f.nodes("option");
	REQUIRE(options.size() == 3);
	CHECK(options[0].name == "Original");
	CHECK(options[0].state.selected == false);
	CHECK(options[1].state.selected == true);
	const std::vector<AccessibleNode> chips = f.nodes("combobox");
	REQUIRE(chips.size() == 2);
	CHECK(chips[0].name == "Date: due");
	CHECK(chips[1].name == "Title: tag");
	CHECK(chips[0].state.expanded == false);
	f.type(Key::Right);
	CHECK(f.nodes("option")[2].state.selected == true); // the state follows the keys
}

TEST_CASE("choose: Left and Right move between the options, and Enter chooses once let go") {
	Fixture f;
	f.open();
	f.type(Key::Right);
	f.type(Key::Right); // wraps to the first
	f.type(Key::Left);  // and back to the last
	f.window->routeKey({Key::Enter, 0, Action::Press, Mods{}});
	CHECK(f.window->choosing()); // not yet: on its release
	f.window->routeKey({Key::Enter, 0, Action::Release, Mods{}});
	CHECK_FALSE(f.window->choosing());
	REQUIRE(f.results.size() == 1);
	CHECK_FALSE(f.results[0].closed);
	CHECK(f.results[0].option == 2);
	CHECK(f.results[0].chips == std::vector<std::size_t>{0, 2});
	CHECK(f.heard == 0);
	CHECK(f.windowSignals == 0);
}

TEST_CASE("choose: Tab moves to the chips, where Space, Enter and the arrows cycle the choices") {
	Fixture f;
	f.open();
	f.type(Key::Tab);   // the first chip
	f.type(Key::Space); // due -> created
	f.type(Key::Tab);   // the second chip
	f.type(Key::Enter); // tag -> name: it cycles, it doesn't choose
	f.type(Key::Left);  // name -> tag
	f.type(Key::Left);  // tag -> note
	CHECK(f.window->choosing());
	CHECK(f.nodes("combobox")[0].name == "Date: created");
	CHECK(f.nodes("combobox")[1].name == "Title: note");
	f.type(Key::Tab, shiftKey); // back to the first chip
	f.type(Key::Tab);           // the second
	f.type(Key::Tab);           // the options
	f.type(Key::Enter);
	REQUIRE(f.results.size() == 1);
	CHECK(f.results[0].option == 1);
	CHECK(f.results[0].chips == std::vector<std::size_t>{1, 1});
}

TEST_CASE("choose: Escape closes it, and the key that opened it can't") {
	Fixture f;
	f.window->routeKey({Key::Escape, 0, Action::Press, Mods{}});
	f.open();
	f.window->routeKey({Key::Escape, 0, Action::Release, Mods{}}); // pressed before it opened
	CHECK(f.window->choosing());
	f.type(Key::Escape);
	CHECK_FALSE(f.window->choosing());
	REQUIRE(f.results.size() == 1);
	CHECK(f.results[0].closed);
}

TEST_CASE("choose: a click on an option chooses it, on a chip cycles it, and outside closes it") {
	Fixture f;
	f.open();
	f.click(f.centreOf("combobox", "Date: due"));
	CHECK(f.window->choosing());
	CHECK(f.nodes("combobox")[0].name == "Date: created");
	f.click(f.centreOf("option", "Board"));
	REQUIRE(f.results.size() == 1);
	CHECK(f.results[0].option == 2);
	CHECK(f.results[0].chips == std::vector<std::size_t>{1, 2});
	f.open();
	f.click({390.0f, 290.0f}); // outside the strip
	REQUIRE(f.results.size() == 2);
	CHECK(f.results[1].closed);
	f.open();
	f.click({100.0f, 60.0f}); // on the highlighted area: outside the strip too
	REQUIRE(f.results.size() == 3);
	CHECK(f.results[2].closed);
	CHECK(f.heard == 0);
	CHECK(f.windowSignals == 0);
}

TEST_CASE("choose: a click that ends elsewhere than it began does nothing") {
	Fixture f;
	f.open();
	const Vec2 option = f.centreOf("option", "Original");
	f.window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, option});
	f.window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, {390.0f, 290.0f}});
	f.window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, {390.0f, 290.0f}});
	f.window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, option});
	CHECK(f.window->choosing());
	CHECK(f.results.empty());
}

TEST_CASE("choose: a key pressKey() presses for a screen reaches nothing, and can't choose") {
	Fixture f;
	f.open();
	f.window->pressKey(*f.list, KeyEvent{Key::Enter, 0, Action::Press, Mods{}}, 'a');
	f.window->pressKey(*f.list, KeyEvent{Key::Escape, 0, Action::Press, Mods{}}, 0);
	CHECK(f.window->choosing());
	CHECK(f.heard == 0);
	CHECK(f.results.empty());
}

TEST_CASE("choose: the screen hears no move, character, scroll or drop, and the hover stays") {
	Fixture f;
	f.window->routeMouseMove({100.0f, 60.0f});
	REQUIRE(f.window->hoveredPanel() == f.list);
	f.heard = f.windowSignals = 0;
	f.open();
	f.window->routeMouseMove({390.0f, 290.0f});
	f.window->routeChar({U'x'});
	f.window->routeScroll({{0.0f, 1.0f}, {100.0f, 60.0f}});
	f.window->routeDrop({{"/a"}, {100.0f, 60.0f}});
	f.window->routeCursorEnter(false);
	CHECK(f.window->hoveredPanel() == f.list);
	CHECK(f.heard == 0);
	CHECK(f.windowSignals == 0);
}

TEST_CASE("choose: it doesn't open over a pick, a question, another choice, or with no option") {
	Fixture f;
	f.open();
	CHECK(f.open() == 0);
	REQUIRE(f.results.size() == 1);
	CHECK(f.results[0].closed); // closed at once
	f.type(Key::Escape);
	CHECK(f.window->choose(ChooseOptions{}, nullptr) == 0);
	f.window->pick({}, nullptr);
	CHECK(f.open() == 0);
}

TEST_CASE("choose: cancelChoose() ends it without its callback, and a question closes it") {
	Fixture f;
	const std::uint64_t id = f.open();
	f.window->cancelChoose(id + 100U); // not it
	CHECK(f.window->choosing());
	f.window->cancelChoose(id);
	CHECK_FALSE(f.window->choosing());
	CHECK(f.results.empty());
	f.open();
	f.window->confirm(Confirmation{"Sure?", "", "", "OK", "Cancel"}, [](bool) {});
	CHECK_FALSE(f.window->choosing());
	f.window->render(); // its callback is deferred
	REQUIRE(f.results.size() == 1);
	CHECK(f.results[0].closed);
}

TEST_CASE("choose: it ends with its window, without its callback") {
	Fixture f;
	f.open();
	f.window->setShouldClose(true);
	CHECK_FALSE(f.window->choosing());
	f.window->setShouldClose(false);
	f.open();
	f.window->setVisible(false);
	CHECK_FALSE(f.window->choosing());
	f.window->render();
	CHECK(f.results.empty());
}

TEST_CASE("choose: it is not drawn while the pick layer is hidden, as in a picture for someone else") {
	Fixture f;
	f.open();
	f.window->setPickLayerVisible(false);
	CHECK_FALSE(f.drawn(f.window->chooser()));
	f.window->setPickLayerVisible(true);
	CHECK(f.drawn(f.window->chooser()));
}

TEST_CASE("mark: it shows at the area's top-right corner, is never hit, and its click reaches no panel") {
	Fixture f;
	int clicked = 0;
	const std::uint64_t id =
	    f.window->showMark(AreaMark{Rect{20.0f, 20.0f, 220.0f, 120.0f}, "", "Lenses"}, [&clicked] { ++clicked; });
	REQUIRE(f.drawn(f.window->areaMark()));
	const Rect frame = f.window->areaMark()->frame();
	CHECK(frame.right <= 220.0f);
	CHECK(frame.top >= 20.0f);
	const Vec2 centre{(frame.left + frame.right) / 2.0f, (frame.top + frame.bottom) / 2.0f};
	CHECK(f.window->panelAt(centre) == f.list); // the pointer still hovers the list
	f.click(centre);
	CHECK(clicked == 1);
	CHECK(f.heard == 0);
	CHECK(f.windowSignals == 0);
	f.window->hideMark(id);
	CHECK(f.window->areaMark() == nullptr);
	f.click(centre); // the list hears it now
	CHECK(clicked == 1);
	CHECK(f.heard == 2);
}

TEST_CASE("mark: hidden for pictures or under a choice, it is neither drawn nor clicked") {
	Fixture f;
	int clicked = 0;
	f.window->showMark(AreaMark{Rect{20.0f, 20.0f, 220.0f, 120.0f}, "", "Lenses"}, [&clicked] { ++clicked; });
	f.window->render();
	const Rect frame = f.window->areaMark()->frame();
	const Vec2 centre{(frame.left + frame.right) / 2.0f, (frame.top + frame.bottom) / 2.0f};
	f.window->setPickLayerVisible(false);
	CHECK_FALSE(f.drawn(f.window->areaMark()));
	f.click(centre);
	CHECK(clicked == 0);
	f.window->setPickLayerVisible(true);
	f.open();
	CHECK_FALSE(f.drawn(f.window->areaMark()));
}
