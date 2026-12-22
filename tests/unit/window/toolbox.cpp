/// @file
/// Window::setTool() and the Toolbox: the strip the window draws, its keys and clicks, what it tells a screen reader,
/// the corner mark, and what the app hears with a tool on (nothing of the person's pointer and keys).

#include "Headless.hpp"
#include "window/Toolboxing.hpp"

#include <affresco/render/Accessibility.hpp>
#include <affresco/render/TextArea.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using affresco::AccessibleNode;
using affresco::Action;
using affresco::Key;
using affresco::KeyEvent;
using affresco::Mods;
using affresco::MouseButton;
using affresco::MouseButtonEvent;
using affresco::Panel;
using affresco::px;
using affresco::Rect;
using affresco::Tool;
using affresco::Vec2;
using affresco::Window;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

constexpr int command = affresco::detail::commandModifier; ///< Mod: Cmd on macOS, Ctrl elsewhere.
constexpr int commandShift = command | 0x0001;             ///< Mod+Shift.

/// A 400 by 300 headless window holding a panel from 20,20 to 220,120: the panel and the window count what they hear,
/// and the window's tool signals are kept.
struct Fixture {
	ManualClock clock;                                                      ///< The window's clock.
	std::unique_ptr<Window> window = createHeadlessWindow(400, 300, clock); ///< The window.
	Panel* part = &window->root().add<Panel>();                             ///< The panel.
	int heard = 0;                                                          ///< Input the panel heard.
	int windowSignals = 0;     ///< The window's onKey, onChar, onMouseMove, onMouseButton and onScroll.
	int toolSignals = 0;       ///< The window's onToolKey, onToolMouseMove and onToolMouseButton.
	std::vector<Tool> tools;   ///< Each tool onToolChanged told.
	std::vector<bool> toggles; ///< Each onToolboxToggled.

	/// Builds the tree and lays it out.
	Fixture() {
		part->setPosition(px(20.0f), px(20.0f));
		part->setSize(px(200.0f), px(100.0f));
		part->onMouseButton.connect([this](const MouseButtonEvent&) { ++heard; });
		part->onKey.connect([this](const KeyEvent&) { ++heard; });
		part->onMouseMove.connect([this](const affresco::MouseMoveEvent&) { ++heard; });
		part->onScroll.connect([this](const affresco::ScrollEvent&) { ++heard; });
		window->onKey.connect([this](const KeyEvent&) { ++windowSignals; });
		window->onChar.connect([this](const affresco::CharEvent&) { ++windowSignals; });
		window->onMouseMove.connect([this](const affresco::MouseMoveEvent&) { ++windowSignals; });
		window->onMouseButton.connect([this](const MouseButtonEvent&) { ++windowSignals; });
		window->onScroll.connect([this](const affresco::ScrollEvent&) { ++windowSignals; });
		window->onToolKey.connect([this](const KeyEvent&) { ++toolSignals; });
		window->onToolMouseMove.connect([this](const affresco::MouseMoveEvent&) { ++toolSignals; });
		window->onToolMouseButton.connect([this](const MouseButtonEvent&) { ++toolSignals; });
		window->onToolChanged.connect([this](Tool tool) { tools.push_back(tool); });
		window->onToolboxToggled.connect([this](bool open) { toggles.push_back(open); });
		window->render();
	}

	/// Presses and lets go of a key, and types its character when it has one.
	/// @param key The key.
	/// @param mods The modifiers.
	void type(Key key, int mods = 0) const {
		window->routeKey({key, 0, Action::Press, Mods{mods}});
		const int code = std::to_underlying(key);
		if(code >= std::to_underlying(Key::A) && code <= std::to_underlying(Key::Z))
			window->routeChar({U'a' + static_cast<char32_t>(code - std::to_underlying(Key::A))});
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

	/// The strip's elements with a role, laid out first.
	/// @param role The role.
	/// @return Them, in tree order.
	[[nodiscard]] std::vector<AccessibleNode> nodes(const std::string& role) const {
		std::vector<AccessibleNode> found;
		const auto walk = [&](const auto& self, const AccessibleNode& node) -> void {
			if(node.role == role) found.push_back(node);
			for(const AccessibleNode& child : node.children) self(self, child);
		};
		window->render();
		REQUIRE(window->toolbox() != nullptr);
		walk(walk, affresco::accessibilityTree(*window->toolbox()));
		return found;
	}

	/// The centre of the strip's button for a tool.
	/// @param name The tool's name.
	/// @return Its centre, laid out.
	[[nodiscard]] Vec2 centreOf(const std::string& name) const {
		window->render();
		const std::vector<Panel*> found = affresco::findByRole(*window->toolbox(), "radio", name);
		REQUIRE(found.size() == 1);
		const Rect frame = found.front()->frame();
		return {(frame.left + frame.right) / 2.0f, (frame.top + frame.bottom) / 2.0f};
	}
};

} // namespace

TEST_CASE("toolbox: closed and with Use by default, it draws nothing") {
	Fixture f;
	CHECK(f.window->tool() == Tool::Use);
	CHECK_FALSE(f.window->toolboxOpen());
	CHECK(f.window->toolbox() == nullptr);
	CHECK(f.window->toolMark() == nullptr);
	CHECK(affresco::detail::takeFrame(*f.window).overlays.empty());
}

TEST_CASE("toolbox: Mod+T opens and closes the strip, its press reaching the app first") {
	Fixture f;
	f.type(Key::T, command);
	CHECK(f.window->toolboxOpen());
	CHECK(f.drawn(f.window->toolbox()));
	CHECK(f.toggles == std::vector<bool>{true});
	CHECK(f.windowSignals == 1); // the press, which the app heard first and took not; the rest is the Toolbox's
	f.type(Key::T, command);
	CHECK_FALSE(f.window->toolboxOpen());
	CHECK(f.window->toolbox() == nullptr);
	CHECK(f.toggles == std::vector<bool>{true, false});
}

TEST_CASE("toolbox: a bare T, or T with another modifier, is the app's: typing never opens the strip") {
	Fixture f;
	f.type(Key::T);
	CHECK(f.windowSignals == 3); // its press, its character and its release
	f.type(Key::T, 0x0004);      // Alt+T
	f.type(Key::T, command | 0x0004);
	CHECK_FALSE(f.window->toolboxOpen());
	CHECK(f.toggles.empty());
	f.window->setTool(Tool::Sculpt); // with a tool on, a bare T is the tool's key, not the strip's
	f.type(Key::T);
	CHECK_FALSE(f.window->toolboxOpen());
}

TEST_CASE("toolbox: Mod+T is the app's when a binding takes it, or a text field has the keys") {
	Fixture f;
	bool bound = false; // a binding that takes every T, Mod+Shift+T's included
	SUBCASE("a binding") {
		bound = true;
		f.window->onKey.connect([&f](const KeyEvent& event) {
			if(event.key == Key::T) f.window->takeKey();
		});
	}
	SUBCASE("a text field") {
		auto& field = f.window->root().add<affresco::TextArea>();
		f.window->setFocus(&field);
	}
	f.type(Key::T, command);
	CHECK_FALSE(f.window->toolboxOpen());
	f.type(Key::T, commandShift); // the Toolbox's, unless the app's binding takes it (a code editor's "reopen")
	CHECK(f.window->toolboxOpen() == !bound);
}

TEST_CASE("toolbox: Mod+Shift+T opens and closes it when the app takes it not, and always with a tool on") {
	Fixture f;
	f.type(Key::T, commandShift);
	CHECK(f.window->toolboxOpen());
	f.type(Key::T, commandShift);
	CHECK_FALSE(f.window->toolboxOpen());
	CHECK(f.windowSignals ==
	      2); // the presses, which the app heard first and took not; their releases are the Toolbox's
	f.window->onKey.connect([&f](const KeyEvent& event) {
		if(event.key == Key::T) f.window->takeKey(); // the app binds it now
	});
	f.window->setTool(Tool::Sculpt);
	const int heard = f.windowSignals;
	f.type(Key::T, commandShift);
	CHECK(f.window->toolboxOpen()); // with a tool on, the app is clay: the key is the Toolbox's first
	CHECK(f.windowSignals == heard);
}

TEST_CASE("toolbox: while open, Mod and V, A, S, W or L choose a tool; Escape returns to Use, then closes it") {
	Fixture f;
	f.type(Key::S, command);
	CHECK(f.window->tool() == Tool::Use); // closed: the app's chord (Mod+S saves)
	f.type(Key::T, command);
	f.type(Key::S);
	CHECK(f.window->tool() == Tool::Use); // a bare letter: the app's, even with the strip open
	f.type(Key::S, command);
	CHECK(f.window->tool() == Tool::Sculpt);
	f.type(Key::W, command);
	CHECK(f.window->tool() == Tool::Wire);
	f.type(Key::V, command);
	CHECK(f.window->tool() == Tool::Use);
	CHECK(f.tools == std::vector<Tool>{Tool::Sculpt, Tool::Wire, Tool::Use});
	f.type(Key::S, command);
	f.type(Key::Escape);
	CHECK(f.window->tool() == Tool::Use);
	CHECK(f.window->toolboxOpen());
	f.type(Key::Escape);
	CHECK_FALSE(f.window->toolboxOpen());
}

// Regression (review M1): with the strip open, typing into a field switched tools, and "a" ran the app's Ask
TEST_CASE("toolbox: with a text field focused, the tools' chords are the text's; Mod+Shift+T and Escape work") {
	Fixture f;
	f.type(Key::T, command);
	REQUIRE(f.window->toolboxOpen());
	auto& field = f.window->root().add<affresco::TextArea>();
	f.window->setFocus(&field);
	const int before = f.windowSignals;
	for(const Key key : {Key::V, Key::A, Key::S, Key::W, Key::L}) f.type(key, command);
	CHECK(f.window->tool() == Tool::Use);
	CHECK(f.tools.empty());
	CHECK(f.window->toolboxOpen());
	CHECK(f.windowSignals == before + 15); // each key's press, character and release reach the app
	f.type(Key::Escape);
	CHECK_FALSE(f.window->toolboxOpen());
	f.type(Key::T, commandShift);
	CHECK(f.window->toolboxOpen());
	f.window->setFocus(nullptr);
	f.type(Key::S, command);
	CHECK(f.window->tool() == Tool::Sculpt);
}

TEST_CASE("toolbox: with the strip open, Mod+C copies in a text field") {
	Fixture f;
	auto& field = f.window->root().add<affresco::TextArea>();
	field.setText("words");
	f.window->setFocus(&field);
	f.window->setToolOffered(Tool::Cut, true);
	f.window->setToolboxOpen(true);
	f.window->render();
	for(const Key key : {Key::A, Key::C}) { // selects it all, then copies: a chord with Mod types no character
		f.window->routeKey({key, 0, Action::Press, Mods{command}});
		f.window->routeKey({key, 0, Action::Release, Mods{command}});
	}
	CHECK(f.window->tool() == Tool::Use);
	CHECK(f.tools.empty());
	CHECK(f.window->clipboardText() == "words");
}

TEST_CASE("toolbox: with the strip closed, Mod+C and Mod+V reach the app, even with Cut out offered") {
	Fixture f;
	f.window->setToolOffered(Tool::Cut, true);
	std::vector<Key> heard;
	f.window->onKey.connect([&heard](const KeyEvent& event) {
		if(event.action == Action::Press) heard.push_back(event.key);
	});
	f.type(Key::C, command);
	f.type(Key::V, command);
	CHECK(heard == std::vector<Key>{Key::C, Key::V});
	CHECK(f.tools.empty());
	f.window->setToolboxOpen(true); // open, the same chords choose a tool and the app hears nothing of them
	f.type(Key::C, command);
	CHECK(heard.size() == 2);
	CHECK(f.tools == std::vector<Tool>{Tool::Cut, Tool::Use}); // no listener points: Use again at once
}

TEST_CASE("toolbox: Layers, once offered, is chosen by Mod+Y with the strip open and is Use again at once") {
	Fixture f;
	f.window->setToolboxOpen(true);
	f.type(Key::Y, command); // not offered: nothing
	CHECK(f.tools.empty());
	f.window->setToolOffered(Tool::Layers, true);
	CHECK(f.window->toolOffered(Tool::Layers));
	CHECK(f.window->toolOffered(Tool::Cut) == false); // the bit next to it is its own
	f.type(Key::Y, command);
	CHECK(f.tools == std::vector<Tool>{Tool::Layers, Tool::Use}); // it points at nothing: its listener opens a panel
}

TEST_CASE("toolbox: with Sculpt or Wire on, the app hears none of the pointer, the keys or the characters") {
	Fixture f;
	f.window->routeMouseMove({50.0f, 50.0f}); // hovered, before
	const int heardBefore = f.heard, signalsBefore = f.windowSignals;
	f.window->setTool(Tool::Sculpt);
	CHECK(f.window->hoveredPanel() == nullptr); // what showed on hover goes
	f.window->routeMouseMove({60.0f, 60.0f});
	f.click({60.0f, 60.0f});
	f.type(Key::X);
	f.window->routeScroll({{0.0f, 1.0f}, {60.0f, 60.0f}});
	f.window->setTool(Tool::Wire);
	f.click({60.0f, 60.0f});
	CHECK(f.heard == heardBefore);
	CHECK(f.windowSignals == signalsBefore);
	CHECK(f.toolSignals == 5); // Sculpt's move, key and click; Wire draws its own lines (Wires.cpp)
	CHECK(f.window->hoveredPanel() == nullptr);
	f.window->setTool(Tool::Use);
	f.window->routeMouseMove({61.0f, 61.0f});
	CHECK(f.heard == heardBefore + 1); // Use: the app again
}

TEST_CASE("toolbox: Mod+T with a tool on opens and closes the strip, the app hearing nothing") {
	Fixture f;
	f.window->setTool(Tool::Sculpt);
	f.type(Key::T, command);
	CHECK(f.window->toolboxOpen());
	f.type(Key::T, command);
	CHECK_FALSE(f.window->toolboxOpen());
	CHECK(f.windowSignals == 0);
	CHECK(f.toolSignals == 0);
}

TEST_CASE("toolbox: the strip is a toolbar of radio buttons, the tool on selected") {
	Fixture f;
	f.window->setToolboxOpen(true);
	CHECK(f.nodes("toolbar").size() == 1);
	const std::vector<AccessibleNode> buttons = f.nodes("radio");
	REQUIRE(buttons.size() == 5);
	CHECK(buttons[0].name == "Use");
	CHECK(buttons[1].name == "Ask");
	CHECK(buttons[4].name == "Lens");
	CHECK(buttons[0].state.selected == true);
	CHECK(buttons[2].state.selected == false);
	f.window->setTool(Tool::Sculpt);
	CHECK(f.nodes("radio")[2].state.selected == true);
	CHECK(f.nodes("radio")[0].state.selected == false);
}

TEST_CASE("toolbox: the strip sits at the bottom of the window, in the middle, and covers what is under it") {
	Fixture f;
	f.part->setPosition(px(0.0f), px(0.0f));
	f.part->setSize(px(400.0f), px(300.0f));
	f.window->setToolboxOpen(true);
	f.window->render();
	const Rect strip = f.window->toolbox()->frame();
	CHECK(strip.bottom <= 300.0f);
	CHECK(strip.bottom >= 280.0f);
	CHECK((strip.left + strip.right) / 2.0f == doctest::Approx(200.0f).epsilon(0.01));
	const int heardBefore = f.heard;
	f.window->routeMouseMove(f.centreOf("Sculpt"));
	f.click(f.centreOf("Sculpt"));
	CHECK(f.window->tool() == Tool::Sculpt);
	CHECK(f.heard == heardBefore);
}

TEST_CASE("toolbox: a click chooses a tool when it ends where it began") {
	Fixture f;
	f.window->setToolboxOpen(true);
	const Vec2 sculpt = f.centreOf("Sculpt"), wire = f.centreOf("Wire");
	f.window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, sculpt});
	f.window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, wire});
	CHECK(f.window->tool() == Tool::Use);
	f.click(wire);
	CHECK(f.window->tool() == Tool::Wire);
	CHECK(f.windowSignals == 0);
	CHECK(f.toolSignals == 0); // the strip's clicks are no tool's
}

TEST_CASE("toolbox: a tool not offered is neither shown nor chosen, and hiding the one on returns to Use") {
	Fixture f;
	f.window->setToolOffered(Tool::Ask, false);
	CHECK_FALSE(f.window->toolOffered(Tool::Ask));
	CHECK(f.window->toolOffered(Tool::Use));
	f.window->setToolboxOpen(true);
	REQUIRE(f.nodes("radio").size() == 4);
	CHECK(f.nodes("radio")[1].name == "Sculpt");
	f.type(Key::A, command);
	CHECK(f.window->tool() == Tool::Use);
	f.window->setTool(Tool::Ask);
	CHECK(f.window->tool() == Tool::Use);
	f.window->setTool(Tool::Wire);
	f.window->setToolOffered(Tool::Wire, false);
	CHECK(f.window->tool() == Tool::Use);
	f.window->setToolOffered(Tool::Use, false); // always offered
	CHECK(f.window->toolOffered(Tool::Use));
}

TEST_CASE("toolbox: Ask and Lens last as long as the pick a listener starts, and are Use again after") {
	Fixture f;
	std::vector<Panel*> picked;
	SUBCASE("no listener points: nothing to point with") {
		f.window->setToolboxOpen(true);
		f.type(Key::L, command);
		CHECK(f.window->tool() == Tool::Use);
		CHECK(f.tools == std::vector<Tool>{Tool::Lens, Tool::Use});
	}
	SUBCASE("a pick, picked") {
		f.window->onToolChanged.connect([&](Tool tool) {
			if(tool == Tool::Lens) f.window->pick({}, [&](Panel* panel) { picked.push_back(panel); });
		});
		f.window->setToolboxOpen(true);
		f.type(Key::L);
		CHECK(f.window->tool() == Tool::Use); // a bare L types
		f.type(Key::L, command);
		CHECK(f.window->tool() == Tool::Lens);
		CHECK(f.window->picking());
		f.window->routeMouseMove({50.0f, 50.0f});
		f.click({50.0f, 50.0f});
		CHECK(f.window->tool() == Tool::Use);
		f.window->render(); // runs what was deferred
		CHECK(picked == std::vector<Panel*>{f.part});
	}
	SUBCASE("a pick, cancelled with Escape") {
		f.window->onToolChanged.connect([&](Tool tool) {
			if(tool == Tool::Ask) f.window->pick({}, [&](Panel* panel) { picked.push_back(panel); });
		});
		f.window->setToolboxOpen(true);
		f.type(Key::A, command);
		CHECK(f.window->tool() == Tool::Ask);
		f.type(Key::Escape);
		CHECK(f.window->tool() == Tool::Use);
		CHECK_FALSE(f.window->picking());
	}
	SUBCASE("another tool chosen: the pick is cancelled") {
		f.window->onToolChanged.connect([&](Tool tool) {
			if(tool == Tool::Ask) f.window->pick({}, [&](Panel* panel) { picked.push_back(panel); });
		});
		f.window->setToolboxOpen(true);
		f.type(Key::A, command);
		f.window->setTool(Tool::Sculpt);
		CHECK(f.window->tool() == Tool::Sculpt);
		CHECK_FALSE(f.window->picking());
		f.window->render();
		CHECK(picked == std::vector<Panel*>{nullptr}); // its caller hears the cancel
	}
	CHECK(f.heard == 0);
}

TEST_CASE("toolbox: the corner mark shows while a tool is on, and its hint while the pointer is over the corner") {
	Fixture f;
	f.window->setTool(Tool::Sculpt);
	REQUIRE(f.window->toolMark() != nullptr);
	CHECK(f.drawn(f.window->toolMark()));
	const Rect dot = f.window->toolMark()->frame();
	CHECK(dot.right - dot.left == doctest::Approx(6.0f));
	CHECK(dot.right <= 400.0f);
	CHECK(dot.bottom <= 300.0f);
	CHECK(dot.left >= 380.0f);
	const std::size_t shown = affresco::detail::takeFrame(*f.window).overlays.size();
	f.window->routeMouseMove({395.0f, 295.0f});
	CHECK(affresco::detail::takeFrame(*f.window).overlays.size() == shown + 1); // "⌘T: tools"
	CHECK(f.window->toolMark()->accessibleLabel() ==
	      "Sculpt is on. " + affresco::detail::chordOf("T").spoken + ": tools");
	f.click({395.0f, 295.0f}); // opens the strip
	CHECK(f.window->toolboxOpen());
	CHECK(f.toolSignals == 1); // the move: the clicks were the mark's
	f.window->setTool(Tool::Use);
	CHECK(f.window->toolMark() == nullptr);
}

TEST_CASE("toolbox: a question has the keys first; the strip's keys wait for it") {
	Fixture f;
	f.window->confirm(affresco::Confirmation{"Sure?", "", "", "OK", "Cancel"}, [](bool) {});
	f.type(Key::T, commandShift);
	CHECK_FALSE(f.window->toolboxOpen());
}

TEST_CASE("toolbox: the tools' names, icons and keys") {
	using affresco::detail::toolKinds;
	CHECK(toolKinds.size() == 10);
	for(std::size_t index = 0; index < toolKinds.size(); ++index) // a tool's entry is at its value: tools only append
		CHECK(static_cast<std::size_t>(std::to_underlying(toolKinds[index].tool)) == index);
	CHECK(toolKinds[0].tool == Tool::Use);
	CHECK(toolKinds[0].key == Key::V);
	CHECK(toolKinds[1].key == Key::A);
	CHECK(toolKinds[2].key == Key::S);
	CHECK(toolKinds[3].key == Key::W);
	CHECK(toolKinds[4].key == Key::L);
	CHECK(toolKinds[5].tool == Tool::Forms);
	CHECK(toolKinds[5].key == Key::F);
	CHECK_FALSE(toolKinds[5].offered); // a host offers it to an app with forms
	CHECK(toolKinds[6].tool == Tool::Cut);
	CHECK(toolKinds[6].key == Key::C);
	CHECK_FALSE(toolKinds[6].offered); // a host offers it where it opens portals
	CHECK(toolKinds[7].tool == Tool::Layers);
	CHECK(toolKinds[7].key == Key::Y);
	CHECK_FALSE(toolKinds[7].offered); // a host offers it where it shows the app's layers
	CHECK(toolKinds[8].tool == Tool::Draw);
	CHECK(toolKinds[8].key == Key::D);
	CHECK_FALSE(toolKinds[8].offered); // a host offers it to an app whose assistant takes drawings
	CHECK(toolKinds[9].tool == Tool::Style);
	CHECK(toolKinds[9].key == Key::P);
	CHECK_FALSE(toolKinds[9].offered); // a host offers it where it styles parts
	for(const affresco::detail::ToolKind& kind : toolKinds) CHECK_FALSE(kind.icon.empty());
}

TEST_CASE("toolbox: a chord is shown and said the platform's way, ⌘L and Command L or Ctrl+L and Control L") {
	using affresco::detail::chordOf;
	const affresco::detail::Chord mac = chordOf("L", 0x0008);
	CHECK(mac.glyph == "command"); // ⌘, an icon in the window's fonts
	CHECK(mac.text == "L");
	CHECK(mac.spoken == "Command L");
	const affresco::detail::Chord other = chordOf("L", 0x0002);
	CHECK(other.glyph.empty());
	CHECK(other.text == "Ctrl+L");
	CHECK(other.spoken == "Control L");
	CHECK(chordOf("T").spoken == chordOf("T", affresco::detail::commandModifier).spoken);
}

TEST_CASE("toolbox: each button says its tool's chord") {
	Fixture f;
	f.window->setToolboxOpen(true);
	const std::vector<AccessibleNode> buttons = f.nodes("radio");
	REQUIRE(buttons.size() == 5);
	CHECK(buttons[4].description == affresco::detail::chordOf("L").spoken);
#ifdef __APPLE__
	CHECK(buttons[4].description == "Command L");
#else
	CHECK(buttons[4].description == "Control L");
#endif
}
