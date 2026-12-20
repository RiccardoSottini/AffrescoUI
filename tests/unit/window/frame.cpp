/// @file
/// Window::setFrame(): the bar a host draws across a window's top, shown while the pointer is in or the window has
/// the focus; its grip moves the window, its pin toggle keeps it on top, its controls and keys call back, its press
/// reaches nothing under it; and Window::routeCloseRequest(), the close a listener may refuse. Headless windows.

#include "Headless.hpp"
#include "window/Frame.hpp"

#include <affresco/render/Accessibility.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using affresco::AccessibleAction;
using affresco::Action;
using affresco::CloseRequest;
using affresco::FrameOptions;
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
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

#ifdef __APPLE__
constexpr int command = 0x0008; ///< Cmd.
#else
constexpr int command = 0x0002; ///< Ctrl.
#endif
constexpr int shift = 0x0001; ///< Shift.

/// A 300 by 200 headless window whose content is one panel filling it, counting the presses it hears and the keys
/// the window's onKey hears, with a frame whose controls count their calls.
struct Fixture {
	ManualClock clock;                                                      ///< The window's clock.
	std::unique_ptr<Window> window = createHeadlessWindow(300, 200, clock); ///< The window.
	Panel* content = &window->root().add<Panel>();                          ///< The app's content.
	int heard = 0;                                                          ///< Presses the content heard.
	int keys = 0;                                                           ///< Keys the window's onKey heard.
	int closes = 0;                                                         ///< FrameOptions::close calls.
	int opens = 0;                                                          ///< FrameOptions::openApplication calls.
	std::vector<bool> pins;                                                 ///< Each FrameOptions::pin call.

	/// Builds the tree and sets the frame.
	Fixture() {
		content->setSize(px(300.0f), px(200.0f));
		content->onMouseButton.connect([this](const MouseButtonEvent&) { ++heard; });
		window->onKey.connect([this](const KeyEvent&) { ++keys; });
		window->setFrame(options());
		window->routeCursorEnter(true);
		window->render();
	}

	/// A frame with every control.
	/// @return Its options.
	[[nodiscard]] FrameOptions options() {
		FrameOptions frame;
		frame.icon = "box";
		frame.title = "Part";
		frame.close = [this] { ++closes; };
		frame.pin = [this](bool pinned) { pins.push_back(pinned); };
		frame.openApplication = [this] { ++opens; };
		return frame;
	}

	/// Presses and lets go of a key.
	/// @param key The key.
	/// @param mods The modifiers.
	void type(Key key, int mods) const {
		window->routeKey({key, 0, Action::Press, Mods{mods}});
		window->routeKey({key, 0, Action::Release, Mods{mods}});
	}

	/// Presses and lets go of the left button at a point.
	/// @param at The point.
	void click(Vec2 at) const {
		window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, at});
		window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, at});
	}

	/// Whether the bar is in what is drawn above the tree.
	/// @return true if it is.
	[[nodiscard]] bool drawn() const {
		const affresco::detail::Frame frame = affresco::detail::takeFrame(*window);
		return std::ranges::find(frame.overlays, window->frameBar()) != frame.overlays.end();
	}

	/// The bar's control with a role and a name, laid out.
	/// @param role The role.
	/// @param name The name.
	/// @return It.
	[[nodiscard]] Panel& control(const std::string& role, const std::string& name) const {
		window->render();
		REQUIRE(window->frameBar() != nullptr);
		const std::vector<Panel*> found = affresco::findByRole(*window->frameBar(), role, name);
		REQUIRE(found.size() == 1);
		return *found.front();
	}

	/// The centre of a control.
	/// @param role Its role.
	/// @param name Its name.
	/// @return Its centre.
	[[nodiscard]] Vec2 centreOf(const std::string& role, const std::string& name) const {
		const Rect area = control(role, name).frame();
		return {(area.left + area.right) / 2.0f, (area.top + area.bottom) / 2.0f};
	}
};

} // namespace

TEST_CASE("frame: none by default; set, a 22-unit bar across the top, shown while the pointer is in or focused") {
	const ManualClock clock;
	const std::unique_ptr<Window> plain = createHeadlessWindow(300, 200, clock);
	CHECK(plain->frameBar() == nullptr);

	Fixture f;
	REQUIRE(f.window->frameBar() != nullptr);
	CHECK(f.window->frameBar()->accessibleRole() == "toolbar");
	CHECK(f.window->frameBar()->accessibleLabel() == "Part");
	CHECK(f.window->frameBar()->frame() == Rect{0.0f, 0.0f, 300.0f, 22.0f});
	CHECK(f.drawn());
	f.window->routeCursorEnter(false);
	f.window->render();
	CHECK_FALSE(f.drawn());

	f.window->setFrame(std::nullopt);
	f.window->render();
	CHECK(f.window->frameBar() == nullptr);
}

TEST_CASE("frame: a press inside the bar reaches nothing under it; below it, the app hears it") {
	Fixture f; // NOLINT(misc-const-correctness): its counters change through the callbacks it connected
	f.click({150.0f, 10.0f});
	CHECK(f.heard == 0);
	f.click({150.0f, 30.0f});
	CHECK(f.heard == 2);
}

TEST_CASE("frame: dragging the grip moves the window by the pointer's way, and nothing hears the drag") {
	Fixture f;
	f.window->setPosition({100.0f, 50.0f});
	f.window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, {40.0f, 10.0f}});
	f.window->routeMouseMove({70.0f, 15.0f});
	CHECK(f.window->position() == Vec2{130.0f, 55.0f});
	f.window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, {70.0f, 15.0f}});
	f.window->routeMouseMove({90.0f, 40.0f}); // let go: the window stays
	CHECK(f.window->position() == Vec2{130.0f, 55.0f});
	CHECK(f.heard == 0);
	CHECK(f.closes == 0);
	CHECK(f.pins.empty());
}

TEST_CASE("frame: setting it keeps the window on top as pinned says, and the pin toggles it and calls back") {
	Fixture f;
	CHECK(f.window->isFloating());
	CHECK(f.control("switch", "Keep on top").accessibleState().selected == true);

	f.click(f.centreOf("switch", "Keep on top"));
	CHECK_FALSE(f.window->isFloating());
	CHECK(f.pins == std::vector<bool>{false});
	CHECK(f.control("switch", "Keep on top").accessibleState().selected == false);

	f.window->setFloating(true); // the host keeps it on top: the toggle follows
	CHECK(f.control("switch", "Keep on top").accessibleState().selected == true);
	CHECK(f.heard == 0);
}

TEST_CASE("frame: Close and Open the app call back, by a click, their accessible action, and their keys") {
	Fixture f;
	f.click(f.centreOf("button", "Close"));
	CHECK(f.closes == 1);
	f.click(f.centreOf("button", "Open the app"));
	CHECK(f.opens == 1);

	CHECK(affresco::performAccessibleAction(*f.window, f.control("button", "Close"), AccessibleAction::Press));
	CHECK(f.closes == 2);
	CHECK(affresco::performAccessibleAction(*f.window, f.control("button", "Open the app"), AccessibleAction::Press));
	CHECK(f.opens == 2);
	CHECK(affresco::performAccessibleAction(*f.window, f.control("switch", "Keep on top"), AccessibleAction::Press));
	CHECK(f.pins == std::vector<bool>{false});

	f.type(Key::W, command);
	CHECK(f.closes == 3);
	f.type(Key::O, command | shift);
	CHECK(f.opens == 3);
	CHECK(f.keys == 0); // nor their presses nor their releases reached the app

	f.type(Key::W, 0); // without the command key, the app's
	f.type(Key::O, command);
	CHECK(f.closes == 3);
	CHECK(f.opens == 3);
	CHECK(f.keys == 4);
}

TEST_CASE("frame: a press begun on one control and let go on another runs neither") {
	Fixture f;
	f.window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, f.centreOf("button", "Close")});
	f.window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, f.centreOf("button", "Open the app")});
	CHECK(f.closes == 0);
	CHECK(f.opens == 0);
}

TEST_CASE("frame: a control with no callback isn't shown, and its key reaches the app") {
	const ManualClock clock;
	const std::unique_ptr<Window> window = createHeadlessWindow(300, 200, clock);
	int heard = 0;
	window->onKey.connect([&heard](const KeyEvent&) { ++heard; });
	FrameOptions frame;
	frame.title = "Bare";
	frame.pinned = false;
	window->setFrame(frame);
	window->render();
	REQUIRE(window->frameBar() != nullptr);
	CHECK(affresco::findByRole(*window->frameBar(), "button").empty());
	CHECK(affresco::findByRole(*window->frameBar(), "switch").empty());
	CHECK_FALSE(window->isFloating());
	window->routeKey({Key::W, 0, Action::Press, Mods{command}});
	CHECK(heard == 1);
}

TEST_CASE("close request: a listener keeps the window open; with none, or none that does, it closes") {
	const ManualClock clock;
	const std::unique_ptr<Window> window = createHeadlessWindow(300, 200, clock);
	CHECK(window->routeCloseRequest());
	CHECK(window->shouldClose());

	window->setShouldClose(false);
	bool keep = true;
	int asked = 0;
	window->onCloseRequested.connect([&](CloseRequest& request) {
		++asked;
		request.keepOpen = keep;
	});
	CHECK_FALSE(window->routeCloseRequest());
	CHECK_FALSE(window->shouldClose());
	keep = false;
	CHECK(window->routeCloseRequest());
	CHECK(window->shouldClose());
	CHECK(asked == 2);
}

TEST_CASE("placement: a headless window remembers its place, kept inside a million units, and its layer") {
	const ManualClock clock;
	const std::unique_ptr<Window> window = createHeadlessWindow(300, 200, clock);
	CHECK(window->position() == Vec2{});
	window->setPosition({-40.0f, 2.0e7f});
	CHECK(window->position() == Vec2{-40.0f, 1.0e6f});
	window->setPosition({std::numeric_limits<float>::quiet_NaN(), 5.0f}); // ignored
	CHECK(window->position() == Vec2{-40.0f, 1.0e6f});
	CHECK_FALSE(window->isFloating());
	window->setFloating(true);
	CHECK(window->isFloating());
}
