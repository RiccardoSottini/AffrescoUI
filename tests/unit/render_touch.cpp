/// @file
/// Touch: what fingers mean (detail::GestureRecogniser, Glide), told from positions and times alone, and what a window
/// does with it (Window::routeTouch()): clicks, menus, scrolls, drags and pinches through the routes of the mouse, the
/// on-screen keyboard and the parts of the window it covers. Headless: no display and no OpenGL.

#include "Headless.hpp"
#include "touch/Gestures.hpp"

#include <affresco/render/Carousel.hpp>
#include <affresco/render/Controls.hpp>
#include <affresco/render/ListView.hpp>
#include <affresco/render/Panel.hpp>
#include <affresco/render/TextArea.hpp>
#include <affresco/render/TextEditor.hpp>
#include <affresco/render/Touch.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <cstdint>
#include <initializer_list>
#include <limits>
#include <memory>
#include <string>
#include <vector>

using affresco::DeviceKind;
using affresco::InputDevice;
using affresco::TextEntry;
using affresco::TouchDrag;
using affresco::TouchPhase;
using affresco::Vec2;
using affresco::detail::createHeadlessWindow;
using affresco::detail::Gesture;
using affresco::detail::GestureKind;
using affresco::detail::GestureRecogniser;
using affresco::detail::ManualClock;
using affresco::detail::TouchFound;

namespace {

/// What gestures are, in order.
/// @param told The gestures.
/// @return Their kinds.
std::vector<GestureKind> kinds(const std::vector<Gesture>& told) {
	std::vector<GestureKind> made;
	made.reserve(told.size());
	for(const Gesture& each : told) made.push_back(each.kind);
	return made;
}

/// Whether gestures are of some kinds, in order.
/// @param told The gestures.
/// @param expected The kinds.
/// @return true if they are.
bool are(const std::vector<Gesture>& told, std::initializer_list<GestureKind> expected) {
	return kinds(told) == std::vector<GestureKind>(expected);
}

/// What rests on nothing that is dragged: a long press there opens a menu.
constexpr TouchFound plain{TouchDrag::None, true};

/// A headless window and what plays fingers on it.
struct Touched {
	ManualClock clock;                        ///< The window's time.
	std::unique_ptr<affresco::Window> window; ///< The window.

	Touched() : window(createHeadlessWindow(400, 300, clock)) {}

	/// Tells the window what a finger did, now.
	/// @param phase What.
	/// @param position Where, in window units.
	/// @param finger Which.
	void finger(TouchPhase phase, Vec2 position, std::int64_t finger = 1) const {
		window->routeTouch({finger, phase, position, clock.seconds()});
	}

	/// Moves the time on in steps of 5 ms, running the timers.
	/// @param milliseconds How long.
	void wait(double milliseconds) {
		for(int left = static_cast<int>(milliseconds); left > 0; left -= 5) {
			clock.advance(5.0);
			window->render();
		}
	}

	/// Touches a point and lifts.
	/// @param at The point.
	void tap(Vec2 at) const {
		finger(TouchPhase::Began, at);
		finger(TouchPhase::Ended, at);
	}

	/// Drags a finger in ten moves, 10 ms apart, without lifting it.
	/// @param from Where it lands.
	/// @param to Where it goes.
	void slide(Vec2 from, Vec2 to) {
		finger(TouchPhase::Began, from);
		for(int i = 1; i <= 10; ++i) {
			wait(10.0);
			const float along = static_cast<float>(i) / 10.0f;
			finger(TouchPhase::Moved, {from.x + (to.x - from.x) * along, from.y + (to.y - from.y) * along});
		}
	}
};

/// Places a panel of a size.
/// @param panel The panel.
/// @param at Its left and top edges.
/// @param size Its size.
/// @return The panel.
affresco::Panel& place(affresco::Panel& panel, Vec2 at, Vec2 size) {
	panel.setPosition(affresco::px(at.x), affresco::px(at.y));
	panel.setSize(affresco::px(size.x), affresco::px(size.y));
	return panel;
}

/// A scrolling panel with content twice as tall as it.
/// @param parent Where it goes.
/// @param at Its left and top edges.
/// @param size Its size.
/// @return The panel.
affresco::Panel& scroller(affresco::Panel& parent, Vec2 at, Vec2 size) {
	affresco::Panel& panel = place(parent.add<affresco::Panel>(), at, size);
	panel.setScrollable(false, true);
	place(panel.add<affresco::Panel>(), {0.0f, 0.0f}, {size.x, size.y * 2.0f});
	return panel;
}

/// The presses a panel got, as the mouse's buttons.
struct Presses {
	int clicks = 0;   ///< Left presses released over it.
	int releases = 0; ///< Left releases, wherever.
	int rights = 0;   ///< Right presses->
	int persons = 0;  ///< Presses that count as the person's own.
};

/// Counts the presses a panel gets from now on.
/// @param window Its window.
/// @param panel The panel.
/// @return The counts, which go on changing.
std::shared_ptr<const Presses> countPresses(affresco::Window& window, affresco::Panel& panel) {
	auto counts = std::make_shared<Presses>();
	panel.onMouseButton.connect([counts, &window, &panel](const affresco::MouseButtonEvent& event) {
		const bool left = event.button == affresco::MouseButton::Left;
		if(event.action == affresco::Action::Press) {
			counts->persons += window.routingOwnPress() ? 1 : 0;
			counts->rights += left ? 0 : 1;
		} else if(left) {
			++counts->releases;
			counts->clicks += panel.frame().contains(event.position) ? 1 : 0;
		}
	});
	return counts;
}

} // namespace

/* The recogniser */

TEST_CASE("touch: a finger that touches and lifts in one place taps") {
	GestureRecogniser fingers;
	CHECK(fingers.idle());
	CHECK(fingers.feed({1, TouchPhase::Began, {50, 50}, 0.0}, plain).empty());
	CHECK_FALSE(fingers.idle());
	CHECK(fingers.feed({1, TouchPhase::Moved, {56, 54}, 0.05}).empty()); // within the slop
	const std::vector<Gesture> told = fingers.feed({1, TouchPhase::Ended, {56, 54}, 0.1});
	REQUIRE(are(told, {GestureKind::Tap}));
	CHECK(told[0].position.x == doctest::Approx(50.0f));
	CHECK(fingers.idle());
}

TEST_CASE("touch: a finger that rests is a long press, told once, whether its time comes or it is lifted late") {
	GestureRecogniser fingers;
	static_cast<void>(fingers.feed({1, TouchPhase::Began, {50, 50}, 1.0}, plain));
	CHECK(fingers.due().value_or(0.0) == doctest::Approx(1.45));
	CHECK(fingers.tick(1.44).empty());
	CHECK(are(fingers.tick(1.45), {GestureKind::LongPress}));
	CHECK_FALSE(fingers.due());
	CHECK(fingers.feed({1, TouchPhase::Moved, {150, 50}, 1.6}).empty()); // over: no drag, no scroll
	CHECK(fingers.feed({1, TouchPhase::Ended, {150, 50}, 1.7}).empty());

	static_cast<void>(fingers.feed({1, TouchPhase::Began, {50, 50}, 3.0}, plain));
	CHECK(are(fingers.feed({1, TouchPhase::Ended, {50, 50}, 3.6}), {GestureKind::LongPress}));

	static_cast<void>(fingers.feed({1, TouchPhase::Began, {50, 50}, 5.0}, {TouchDrag::None, false}));
	CHECK_FALSE(fingers.due()); // nothing to open there
	CHECK(are(fingers.feed({1, TouchPhase::Ended, {50, 50}, 6.0}), {GestureKind::Tap}));
}

TEST_CASE("touch: a finger that sets off pans from the edge of its slop, along the axis it took") {
	GestureRecogniser fingers;
	static_cast<void>(fingers.feed({1, TouchPhase::Began, {100, 100}, 0.0}, plain));
	const std::vector<Gesture> first = fingers.feed({1, TouchPhase::Moved, {102, 70}, 0.02});
	REQUIRE(are(first, {GestureKind::Pan}));
	CHECK(first[0].moved.x == 0.0f); // mostly up: it stays up and down
	CHECK(first[0].moved.y == doctest::Approx(-20.0f).epsilon(0.01));
	const std::vector<Gesture> second = fingers.feed({1, TouchPhase::Moved, {130, 40}, 0.04});
	REQUIRE(are(second, {GestureKind::Pan}));
	CHECK(second[0].moved.x == 0.0f);
	CHECK(second[0].moved.y == doctest::Approx(-30.0f));
	const std::vector<Gesture> last = fingers.feed({1, TouchPhase::Ended, {130, 40}, 0.05});
	REQUIRE(are(last, {GestureKind::PanEnded}));
	CHECK(last[0].velocity.x == 0.0f);
	CHECK(last[0].velocity.y == doctest::Approx(-1500.0f).epsilon(0.01));

	// Lifted after a rest, it has no speed
	static_cast<void>(fingers.feed({1, TouchPhase::Began, {100, 100}, 1.0}, plain));
	static_cast<void>(fingers.feed({1, TouchPhase::Moved, {130, 128}, 1.02}));
	const std::vector<Gesture> rested = fingers.feed({1, TouchPhase::Ended, {130, 128}, 1.3});
	REQUIRE(are(rested, {GestureKind::PanEnded}));
	CHECK(rested[0].velocity.y == 0.0f);
}

TEST_CASE("touch: what takes a drag is dragged at once, along its own axis only") {
	GestureRecogniser fingers;
	static_cast<void>(fingers.feed({1, TouchPhase::Began, {100, 100}, 0.0}, {TouchDrag::Horizontal, true}));
	const std::vector<Gesture> began = fingers.feed({1, TouchPhase::Moved, {120, 102}, 0.02});
	REQUIRE(are(began, {GestureKind::DragBegan, GestureKind::Dragged}));
	CHECK(began[0].position.x == doctest::Approx(100.0f)); // pressed where it landed
	CHECK(began[1].position.x == doctest::Approx(120.0f));
	CHECK(are(fingers.feed({1, TouchPhase::Moved, {120, 160}, 0.04}), {GestureKind::Dragged}));
	CHECK(are(fingers.feed({1, TouchPhase::Ended, {120, 160}, 0.05}), {GestureKind::DragEnded}));

	static_cast<void>(fingers.feed({1, TouchPhase::Began, {100, 100}, 1.0}, {TouchDrag::Horizontal, true}));
	CHECK(are(fingers.feed({1, TouchPhase::Moved, {102, 120}, 1.02}), {GestureKind::Pan}));
	static_cast<void>(fingers.feed({1, TouchPhase::Ended, {102, 120}, 1.03}));

	static_cast<void>(fingers.feed({1, TouchPhase::Began, {100, 100}, 2.0}, {TouchDrag::Vertical, true}));
	CHECK(are(fingers.feed({1, TouchPhase::Moved, {102, 120}, 2.02}), {GestureKind::DragBegan, GestureKind::Dragged}));
}

TEST_CASE("touch: what is dragged after a rest pans before it, and is held after it") {
	GestureRecogniser fingers;
	static_cast<void>(fingers.feed({1, TouchPhase::Began, {100, 100}, 0.0}, {TouchDrag::AfterHold, true}));
	CHECK(are(fingers.feed({1, TouchPhase::Moved, {100, 120}, 0.1}), {GestureKind::Pan}));
	static_cast<void>(fingers.feed({1, TouchPhase::Ended, {100, 120}, 0.11}));

	static_cast<void>(fingers.feed({1, TouchPhase::Began, {100, 100}, 1.0}, {TouchDrag::AfterHold, true}));
	CHECK(are(fingers.tick(1.5), {GestureKind::DragBegan}));
	CHECK(fingers.feed({1, TouchPhase::Moved, {104, 100}, 1.6}).empty()); // still at rest
	CHECK(are(fingers.feed({1, TouchPhase::Moved, {100, 140}, 1.7}), {GestureKind::Dragged}));
	CHECK(are(fingers.feed({1, TouchPhase::Ended, {100, 140}, 1.8}), {GestureKind::DragEnded}));

	// Lifted without a move: what it held wasn't dragged
	static_cast<void>(fingers.feed({1, TouchPhase::Began, {100, 100}, 3.0}, {TouchDrag::AfterHold, true}));
	static_cast<void>(fingers.tick(3.5));
	CHECK(are(fingers.feed({1, TouchPhase::Ended, {100, 100}, 3.6}), {GestureKind::HoldLifted}));

	// A finger whose late move takes it away wasn't resting
	static_cast<void>(fingers.feed({1, TouchPhase::Began, {100, 100}, 5.0}, {TouchDrag::AfterHold, true}));
	CHECK(are(fingers.feed({1, TouchPhase::Moved, {100, 150}, 5.6}), {GestureKind::Pan}));
}

TEST_CASE("touch: what is held down is pressed from the touch to the lift") {
	GestureRecogniser fingers;
	CHECK(are(fingers.feed({1, TouchPhase::Began, {10, 10}, 0.0}, {TouchDrag::Held, true}), {GestureKind::DragBegan}));
	CHECK(are(fingers.feed({1, TouchPhase::Ended, {10, 10}, 2.0}), {GestureKind::DragEnded}));
}

TEST_CASE("touch: two fingers pinch about their middle, and what one leaves does nothing more") {
	GestureRecogniser fingers;
	static_cast<void>(fingers.feed({1, TouchPhase::Began, {100, 100}, 0.0}, plain));
	const std::vector<Gesture> began = fingers.feed({2, TouchPhase::Began, {200, 100}, 0.05});
	REQUIRE(are(began, {GestureKind::PinchBegan}));
	CHECK(began[0].position.x == doctest::Approx(150.0f));
	CHECK_FALSE(fingers.due());
	const std::vector<Gesture> apart = fingers.feed({2, TouchPhase::Moved, {300, 100}, 0.1});
	REQUIRE(are(apart, {GestureKind::Pinched}));
	CHECK(apart[0].factor == doctest::Approx(2.0f));
	CHECK(apart[0].moved.x == doctest::Approx(50.0f));
	CHECK(apart[0].position.x == doctest::Approx(200.0f));
	CHECK(fingers.feed({3, TouchPhase::Began, {10, 10}, 0.12}).empty()); // a third one is ignored
	CHECK(fingers.feed({3, TouchPhase::Moved, {90, 10}, 0.13}).empty());
	CHECK(are(fingers.feed({1, TouchPhase::Ended, {100, 100}, 0.2}), {GestureKind::PinchEnded}));
	CHECK(fingers.feed({2, TouchPhase::Moved, {350, 100}, 0.25}).empty());
	CHECK(fingers.feed({3, TouchPhase::Ended, {90, 10}, 0.26}).empty());
	CHECK(fingers.feed({2, TouchPhase::Ended, {350, 100}, 0.3}).empty());
	CHECK(fingers.idle());
}

TEST_CASE("touch: a second finger ends a pan and an early drag, not one that is under way") {
	GestureRecogniser fingers;
	static_cast<void>(fingers.feed({1, TouchPhase::Began, {100, 100}, 0.0}, plain));
	static_cast<void>(fingers.feed({1, TouchPhase::Moved, {100, 130}, 0.02}));
	const std::vector<Gesture> panned = fingers.feed({2, TouchPhase::Began, {200, 130}, 0.03});
	REQUIRE(are(panned, {GestureKind::PanEnded, GestureKind::PinchBegan}));
	CHECK(panned[0].velocity.y == 0.0f); // it doesn't glide on
	static_cast<void>(fingers.feed({1, TouchPhase::Ended, {100, 130}, 0.1}));
	static_cast<void>(fingers.feed({2, TouchPhase::Ended, {200, 130}, 0.1}));

	static_cast<void>(fingers.feed({1, TouchPhase::Began, {100, 100}, 1.0}, {TouchDrag::Any, true}));
	static_cast<void>(fingers.feed({1, TouchPhase::Moved, {120, 100}, 1.02}));
	CHECK(are(fingers.feed({2, TouchPhase::Began, {200, 100}, 1.1}),
	          {GestureKind::DragDropped, GestureKind::PinchBegan}));
	static_cast<void>(fingers.feed({1, TouchPhase::Ended, {120, 100}, 1.2}));
	static_cast<void>(fingers.feed({2, TouchPhase::Ended, {200, 100}, 1.2}));

	static_cast<void>(fingers.feed({1, TouchPhase::Began, {100, 100}, 2.0}, {TouchDrag::Any, true}));
	static_cast<void>(fingers.feed({1, TouchPhase::Moved, {120, 100}, 2.02}));
	CHECK(fingers.feed({2, TouchPhase::Began, {200, 100}, 2.9}).empty());
	CHECK(are(fingers.feed({1, TouchPhase::Moved, {140, 100}, 3.0}), {GestureKind::Dragged}));
	CHECK(are(fingers.feed({1, TouchPhase::Ended, {140, 100}, 3.1}), {GestureKind::DragEnded}));
}

TEST_CASE("touch: fingers on one point zoom by numbers that stay finite") {
	GestureRecogniser fingers;
	static_cast<void>(fingers.feed({1, TouchPhase::Began, {100, 100}, 0.0}, plain));
	static_cast<void>(fingers.feed({2, TouchPhase::Began, {100, 100}, 0.0}));
	const std::vector<Gesture> same = fingers.feed({2, TouchPhase::Moved, {101, 100}, 0.1});
	REQUIRE(are(same, {GestureKind::Pinched}));
	CHECK(same[0].factor == doctest::Approx(1.0f));
}

TEST_CASE("touch: a finger the system takes does nothing it was doing") {
	GestureRecogniser fingers;
	static_cast<void>(fingers.feed({1, TouchPhase::Began, {100, 100}, 0.0}, plain));
	CHECK(fingers.feed({1, TouchPhase::Cancelled, {100, 100}, 9.0}).empty()); // no tap, no long press
	CHECK(fingers.idle());

	static_cast<void>(fingers.feed({1, TouchPhase::Began, {100, 100}, 10.0}, {TouchDrag::Any, true}));
	static_cast<void>(fingers.feed({1, TouchPhase::Moved, {130, 100}, 10.1}));
	CHECK(are(fingers.feed({1, TouchPhase::Cancelled, {130, 100}, 10.2}), {GestureKind::DragDropped}));

	static_cast<void>(fingers.feed({1, TouchPhase::Began, {100, 100}, 11.0}, plain));
	static_cast<void>(fingers.feed({1, TouchPhase::Moved, {130, 100}, 11.02}));
	const std::vector<Gesture> panned = fingers.feed({1, TouchPhase::Cancelled, {130, 100}, 11.03});
	REQUIRE(are(panned, {GestureKind::PanEnded}));
	CHECK(panned[0].velocity.x == 0.0f);
}

TEST_CASE("touch: what a platform tells wrongly is ignored") {
	GestureRecogniser fingers;
	const float nan = std::numeric_limits<float>::quiet_NaN();
	CHECK(fingers.feed({1, TouchPhase::Began, {nan, 0}, 0.0}, plain).empty());
	CHECK(fingers.idle());
	CHECK(fingers.feed({7, TouchPhase::Ended, {1, 1}, 0.0}).empty()); // a finger that never landed
	CHECK(fingers.feed({7, TouchPhase::Moved, {1, 1}, 0.0}).empty());
	for(std::int64_t id = 0; id < 40; ++id)
		static_cast<void>(fingers.feed({id, TouchPhase::Began, {1, 1}, 0.0}, plain));
	for(std::int64_t id = 0; id < 40; ++id) static_cast<void>(fingers.feed({id, TouchPhase::Ended, {1, 1}, 0.1}));
	CHECK(fingers.idle());
}

TEST_CASE("touch: a glide slows down and ends, however often it is asked") {
	affresco::detail::Glide often, seldom;
	CHECK_FALSE(often.start({30.0f, 0.0f}, 0.0)); // too slow to go on
	REQUIRE(often.start({0.0f, -1000.0f}, 0.0));
	REQUIRE(seldom.start({0.0f, -1000.0f}, 0.0));
	float first = 0.0f, last = 0.0f, travelled = 0.0f;
	for(int i = 1; i <= 100 && often.going(); ++i) {
		last = often.advance(i * 0.02).y;
		if(i == 1) first = last;
		travelled += last;
	}
	CHECK(first < last); // both negative: the first step is the longest
	CHECK(travelled == doctest::Approx(-325.0f).epsilon(0.05));
	CHECK(seldom.advance(0.5).y + seldom.advance(2.0).y == doctest::Approx(travelled).epsilon(0.02));
	CHECK_FALSE(often.going());
	CHECK_FALSE(seldom.going());
	CHECK(seldom.advance(3.0).y == 0.0f);
}

/* The window */

TEST_CASE("touch: a tap clicks, focuses, counts as the person's press and leaves no hover") {
	Touched touched;
	affresco::Panel& button = place(touched.window->root().add<affresco::Panel>(), {20, 20}, {80, 30});
	button.setCursor(affresco::Cursor::Hand);
	const std::shared_ptr<const Presses> presses = countPresses(*touched.window, button);
	std::vector<bool> hovers;
	button.onHover.connect([&hovers](bool over) { hovers.push_back(over); });
	CHECK(touched.window->pointerDevice() == InputDevice::Mouse);

	touched.tap({60, 35});
	CHECK(presses->clicks == 1);
	CHECK(presses->persons == 1);
	CHECK(button.hasFocus());
	CHECK_FALSE(touched.window->hoveredPanel());
	CHECK((hovers.empty() || !hovers.back()));
	CHECK(touched.window->pointerDevice() == InputDevice::Touch);

	touched.window->routeMouseMove({60, 35});
	CHECK(touched.window->pointerDevice() == InputDevice::Mouse);
	CHECK(touched.window->hoveredPanel() == &button);
}

TEST_CASE("touch: a tap beside a small target reaches it, within the reach only") {
	Touched touched;
	affresco::Panel& button = place(touched.window->root().add<affresco::Panel>(), {100, 100}, {16, 16});
	button.setCursor(affresco::Cursor::Hand);
	const std::shared_ptr<const Presses> presses = countPresses(*touched.window, button);
	touched.tap({92, 108});
	CHECK(presses->clicks == 1);
	touched.tap({108, 125});
	CHECK(presses->clicks == 2);
	touched.tap({80, 108});
	CHECK(presses->clicks == 2);
	// Precise as ever with the mouse
	touched.window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, {}, {92, 108}});
	touched.window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, {}, {92, 108}});
	CHECK(presses->clicks == 2);
}

TEST_CASE("touch: a long press is a right click, and no click") {
	Touched touched;
	affresco::Panel& panel = place(touched.window->root().add<affresco::Panel>(), {0, 0}, {200, 200});
	const std::shared_ptr<const Presses> presses = countPresses(*touched.window, panel);
	touched.finger(TouchPhase::Began, {50, 50});
	touched.wait(440.0);
	CHECK(presses->rights == 0);
	touched.wait(20.0);
	CHECK(presses->rights == 1); // before the finger is lifted
	touched.finger(TouchPhase::Ended, {50, 50});
	CHECK(presses->clicks == 0);
	CHECK(presses->rights == 1);
}

TEST_CASE("touch: a pan scrolls with the finger, glides on, and the next touch stops it without a tap") {
	Touched touched;
	affresco::Panel& list = scroller(touched.window->root(), {0, 0}, {200, 1000});
	list.setSize(affresco::px(200.0f), affresco::px(200.0f)); // 1,800 units to scroll
	const std::shared_ptr<const Presses> presses = countPresses(*touched.window, *list.children().front());
	touched.window->render();
	touched.slide({100, 180}, {100, 80});
	CHECK(list.scrollOffset().y == doctest::Approx(90.0f).epsilon(0.02)); // all but the slop
	touched.finger(TouchPhase::Ended, {100, 80});
	const float lifted = list.scrollOffset().y;
	touched.wait(100.0);
	const float gliding = list.scrollOffset().y;
	CHECK(gliding > lifted + 20.0f);
	touched.tap({100, 100});
	CHECK(presses->clicks == 0);
	const float stopped = list.scrollOffset().y;
	touched.wait(300.0);
	CHECK(list.scrollOffset().y == stopped);
	touched.tap({100, 100});
	CHECK(presses->clicks == 1);
}

TEST_CASE("touch: a pan goes to the innermost scroller that can move, then to the one around it") {
	Touched touched;
	affresco::Panel& outer = place(touched.window->root().add<affresco::Panel>(), {0, 0}, {300, 200});
	outer.setScrollable(false, true);
	place(outer.add<affresco::Panel>(), {0, 0}, {300, 800});
	const affresco::Panel& inner = scroller(outer, {0, 0}, {300, 100}); // 100 units to scroll
	touched.window->render();
	touched.slide({100, 90}, {100, 20});
	CHECK(inner.scrollOffset().y == doctest::Approx(60.0f).epsilon(0.02));
	CHECK(outer.scrollOffset().y == 0.0f);
	touched.finger(TouchPhase::Moved, {100, -60});
	CHECK(inner.scrollOffset().y == doctest::Approx(100.0f));
	touched.finger(TouchPhase::Moved, {100, -90});
	CHECK(outer.scrollOffset().y == doctest::Approx(30.0f));
	touched.finger(TouchPhase::Cancelled, {100, -90});
	const float left = outer.scrollOffset().y;
	touched.wait(200.0);
	CHECK(outer.scrollOffset().y == left); // taken away: it doesn't glide
}

TEST_CASE("touch: a list that draws its own rows scrolls under a finger") {
	Touched touched;
	auto& list = touched.window->root().add<affresco::ListView>();
	place(list, {0, 0}, {200, 200});
	list.setModel(std::make_shared<affresco::ItemList>(std::vector<affresco::ListItem>(100)));
	touched.window->render();
	touched.slide({100, 190}, {100, -900});
	CHECK(list.scrollPosition() > 900.0f);
}

TEST_CASE("touch: a slider is dragged sideways at once, and scrolls its list up and down") {
	Touched touched;
	affresco::Panel& list = scroller(touched.window->root(), {0, 0}, {300, 200});
	auto& slider = list.add<affresco::Slider>();
	place(slider, {20, 80}, {200, 30});
	slider.setRange(0.0, 100.0, 0.0);
	touched.window->render();
	touched.slide({60, 95}, {120, 95});
	touched.finger(TouchPhase::Ended, {120, 95});
	CHECK(slider.value() > 30.0);
	CHECK(list.scrollOffset().y == 0.0f);
	const double value = slider.value();
	touched.slide({60, 95}, {60, 35});
	touched.finger(TouchPhase::Ended, {60, 35});
	CHECK(slider.value() == value);
	CHECK(list.scrollOffset().y > 40.0f);
}

TEST_CASE("touch: a finger taken away undoes the press without a click") {
	Touched touched;
	affresco::Panel& panel = place(touched.window->root().add<affresco::Panel>(), {0, 0}, {200, 200});
	panel.setTouchDrag(TouchDrag::Held);
	const std::shared_ptr<const Presses> presses = countPresses(*touched.window, panel);
	touched.finger(TouchPhase::Began, {50, 50});
	CHECK(presses->persons == 1);
	touched.finger(TouchPhase::Cancelled, {50, 50});
	CHECK(presses->clicks == 0);
	CHECK(presses->releases == 1);
	touched.finger(TouchPhase::Began, {50, 50});
	touched.finger(TouchPhase::Ended, {50, 50});
	CHECK(presses->clicks == 1);
}

TEST_CASE("touch: a swipe turns one page of a carousel") {
	Touched touched;
	auto& pages = touched.window->root().add<affresco::Carousel>();
	place(pages, {0, 0}, {300, 200});
	for(int i = 0; i < 4; ++i) pages.add<affresco::Panel>();
	touched.window->render();
	touched.slide({250, 100}, {60, 100});
	touched.finger(TouchPhase::Ended, {60, 100});
	touched.wait(500.0);
	CHECK(pages.index() == 1);
}

TEST_CASE("touch: the device a window is on is told once per change") {
	Touched touched;
	int told = 0;
	touched.window->onDevice.connect([&] { ++told; });
	CHECK(touched.window->device() == DeviceKind::Desktop);
	CHECK(touched.window->safeArea() == affresco::SafeArea{});
	touched.window->setDevice(DeviceKind::Phone);
	touched.window->setDevice(DeviceKind::Phone);
	CHECK(told == 1);
	touched.window->setSafeArea({47.0f, 0.0f, 34.0f, 0.0f});
	touched.window->setSafeArea({47.0f, 0.0f, 34.0f, 0.0f});
	CHECK(told == 2);
	touched.window->setSafeArea({-5.0f, std::numeric_limits<float>::infinity(), 34.0f, 0.0f});
	CHECK(touched.window->safeArea() == affresco::SafeArea{0.0f, 0.0f, 34.0f, 0.0f});
	touched.tap({5, 5});
	CHECK(told == 4);
}

TEST_CASE("touch: a tap on a field asks for the keyboard, which a mouse click doesn't") {
	Touched touched;
	auto& field = touched.window->root().add<affresco::TextArea>();
	place(field, {20, 20}, {200, 30});
	touched.window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, {}, {60, 35}});
	touched.window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, {}, {60, 35}});
	touched.window->render();
	CHECK(field.hasFocus());
	CHECK(touched.window->onScreenKeyboard() == TextEntry::None);

	touched.tap({60, 35});
	CHECK(touched.window->onScreenKeyboard() == TextEntry::Line);
	touched.window->routeChar({U'h'});
	touched.window->routeChar({U'i'});
	CHECK(field.text() == "hi");
	touched.window->onScreenKeyboardHidden(); // by the person: the field keeps the focus
	CHECK(touched.window->onScreenKeyboard() == TextEntry::None);
	CHECK(field.hasFocus());
	touched.tap({60, 35});
	CHECK(touched.window->onScreenKeyboard() == TextEntry::Line);
	touched.window->setFocus(nullptr);
	touched.window->render();
	CHECK(touched.window->onScreenKeyboard() == TextEntry::None);
}

TEST_CASE("touch: text pasted in the page goes in whole, by the field's own rules and as one step of undo") {
	const Touched touched;
	auto& field = touched.window->root().add<affresco::TextArea>();
	place(field, {20, 20}, {200, 30});
	field.setMaxLength(5);
	int changes = 0, enters = 0;
	field.onTextChanged.connect([&changes](const std::string&) { ++changes; });
	touched.window->onKey.connect(
	    [&enters](const affresco::KeyEvent& event) { enters += event.key == affresco::Key::Enter; });
	touched.window->setClipboardText("copied before");
	touched.tap({60, 35});
	touched.window->routePaste("");
	touched.window->routePaste("ab\ncdefgh");
	CHECK(field.text() == "ab cd"); // one line, and no longer than it may be
	CHECK(changes == 1);
	CHECK(enters == 0);
	CHECK(touched.window->clipboardText() == "copied before");

	auto& editor = touched.window->root().add<affresco::TextEditor>();
	place(editor, {20, 80}, {300, 200});
	touched.tap({60, 120});
	editor.setText("start ");
	editor.selectRange({0, 6}, {0, 6});
	const std::string block = std::string(100'000, 'x') + "\nend";
	touched.window->routePaste(block);
	CHECK((editor.text() == "start " + block));
	touched.window->routeKey({affresco::Key::Z, 0, affresco::Action::Press, affresco::Mods{0x2}});
	CHECK(editor.text() == "start ");
	editor.setReadOnly(true);
	touched.window->routePaste("no");
	CHECK(editor.text() == "start ");
}

TEST_CASE("touch: the field typed into stays above the keyboard, and the content comes back down after") {
	Touched touched;
	auto& field = touched.window->root().add<affresco::TextArea>();
	place(field, {20, 250}, {200, 30});
	touched.window->render();
	touched.tap({60, 265});
	touched.window->setSafeArea({0.0f, 0.0f, 120.0f, 0.0f});
	touched.window->render();
	CHECK(field.frame().bottom <= 180.0f);
	CHECK(field.frame().top >= 0.0f);
	touched.window->setSafeArea({});
	touched.window->render();
	CHECK(field.frame().top == doctest::Approx(250.0f));

	// In a list that scrolls, the list scrolls instead
	affresco::Panel& list = scroller(touched.window->root(), {230, 0}, {150, 300});
	auto& low = list.add<affresco::TextArea>();
	place(low, {0, 260}, {140, 30});
	touched.window->render();
	touched.tap({260, 275});
	touched.window->setSafeArea({0.0f, 0.0f, 120.0f, 0.0f});
	touched.window->render();
	CHECK(list.scrollOffset().y > 100.0f);
	CHECK(low.frame().bottom <= 180.0f);
	CHECK(list.frame().top == doctest::Approx(0.0f));
}
