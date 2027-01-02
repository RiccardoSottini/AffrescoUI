/// @file
/// Window's touch input: what the gestures of the fingers do, through the routes of the mouse (WindowInput.cpp), the
/// on-screen keyboard, and what the window knows of its device.

#include "Sculpting.hpp"
#include "Sketching.hpp"
#include "Touching.hpp"

#include "platform/Platform.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <numbers>
#include <optional>
#include <utility>

namespace affresco {

namespace {

constexpr float scrollStep = 24.0f;             ///< Pixels per wheel step: what a pan says to scroll handlers.
constexpr double glideStepMs = 1000.0 / 120.0;  ///< How often a scroll that goes on moves.
constexpr Vec2 nowhere{-100000.0f, -100000.0f}; ///< A place no panel is at.
constexpr float entryMargin = 8.0f;             ///< The room left under the text typed, above an on-screen keyboard.
constexpr int tapTurns = 4;                     ///< The frames a tap's consequences may take to give a text the focus.
constexpr int around = 16;                      ///< How many directions are searched for something near a finger.

/// A window point in a panel's layout space.
/// @param panel The panel.
/// @param point In window units.
/// @return It; unchanged for a panel its transforms flatten.
[[nodiscard]] Vec2 localTo(const Panel& panel, Vec2 point) { return panel.toLocal(point).value_or(point); }

/// Finds the nearest point around a finger that something is at.
/// @tparam Found Callable with a point, in window units, returning bool.
/// @param position The finger.
/// @param found Whether what is looked for is at a point.
/// @return How far the point is from the finger, or std::nullopt.
template <typename Found> [[nodiscard]] std::optional<Vec2> nearest(Vec2 position, const Found& found) {
	for(const float reach : {touchReach / 3.0f, touchReach * 2.0f / 3.0f, touchReach})
		for(int turn = 0; turn < around; ++turn) {
			const float angle =
			    static_cast<float>(turn) * 2.0f * std::numbers::pi_v<float> / static_cast<float>(around);
			const Vec2 offset{reach * std::cos(angle), reach * std::sin(angle)};
			if(found(Vec2{position.x + offset.x, position.y + offset.y})) return offset;
		}
	return std::nullopt;
}

/// Whether a finger drags a panel it touched through something in it that scrolls.
/// @param drag What the panel says a finger does to it.
/// @param sideways Whether what is in between scrolls sideways.
/// @param upDown Whether it scrolls up and down.
/// @return true if nothing in between takes the finger's way first; false for a panel not dragged at once.
[[nodiscard]] bool reached(TouchDrag drag, bool sideways, bool upDown) noexcept {
	switch(drag) {
	case TouchDrag::None:
	case TouchDrag::AfterHold:
		return false;
	case TouchDrag::Horizontal:
		return !sideways;
	case TouchDrag::Vertical:
		return !upDown;
	case TouchDrag::Any:
	case TouchDrag::Handle:
	case TouchDrag::Held:
		break;
	}
	return !sideways && !upDown;
}

/// A covered edge as a window can use it.
/// @param value What the platform said, in window units.
/// @return It; 0 when it isn't a finite number or is negative.
[[nodiscard]] float covered(float value) noexcept { return std::isfinite(value) ? std::max(value, 0.0f) : 0.0f; }

} // namespace

/* The device */

void Window::setPointerDevice(InputDevice device) {
	if(std::exchange(pointerDevice_, device) == device) return;
	showWhileScrolled(nullptr);
	invalidate(); // every scroll bar shows for a mouse, and none for a finger at rest
	onDevice();
	if(routing_ == 0) runDeferred();
}

void Window::setDevice(DeviceKind device) {
	if(std::exchange(device_, device) == device) return;
	onDevice();
	if(routing_ == 0) runDeferred();
}

void Window::setInBrowser(bool browser) {
	if(std::exchange(inBrowser_, browser) == browser) return;
	onDevice();
	if(routing_ == 0) runDeferred();
}

void Window::setSafeArea(const SafeArea& area) {
	const SafeArea now{covered(area.top), covered(area.right), covered(area.bottom), covered(area.left)};
	if(std::exchange(safeArea_, now) == now) return;
	requestFrame(); // which brings the text typed into the part left
	onDevice();
	if(routing_ == 0) runDeferred();
}

/* What a finger finds */

bool Window::usingApp() const noexcept {
	return !asking_ && !picking_ && !sketching_ && !choosing_ && !sculpting_ && tool_ == Tool::Use;
}

TouchDrag Window::dragOn(const Panel& panel, Vec2 position) {
	const TouchDrag drag = panel.touchDrag(localTo(panel, position));
	const bool divider = panel.cursor() == Cursor::ResizeHorizontal || panel.cursor() == Cursor::ResizeVertical;
	return drag == TouchDrag::Any && divider ? TouchDrag::Handle : drag;
}

TouchDrag Window::dragFrom(const Panel* hit, Vec2 position) {
	bool sideways = false, upDown = false; // whether what was passed on the way up scrolls
	bool held = false;                     // whether something is dragged after a rest
	for(const Panel* panel = hit; panel; panel = panel->parent_) {
		const TouchDrag drag = dragOn(*panel, position);
		if(drag == TouchDrag::AfterHold) held = true;
		else if(reached(drag, sideways, upDown)) {
			if(!held) return drag;
			// On what moves with any drag, as the mouse has it: at once
			if(drag != TouchDrag::Horizontal && drag != TouchDrag::Vertical) return TouchDrag::Any;
		}
		sideways = sideways || panel->pans(true);
		upDown = upDown || panel->pans(false);
	}
	return held ? TouchDrag::AfterHold : TouchDrag::None;
}

detail::TouchFound Window::touchFound(Vec2 position) {
	if(asking_) return {dragFrom(panelAt(position), position), false};
	// The Toolbox and the frame are dragged by their grips; a drawing, sculpting and the tools hear a press at once
	if(overOverlays(position) || sketching_) return {TouchDrag::Any, false};
	if(picking_ || choosing_) return {TouchDrag::None, false};
	if(!usingApp()) return {TouchDrag::Any, false};
	const TouchDrag drag = dragFrom(panelAt(position), position);
	if(drag == TouchDrag::None || drag == TouchDrag::AfterHold)
		if(const std::optional<Vec2> offset = handleNear(position)) {
			touching_->reached = *offset;
			return {TouchDrag::Handle, true};
		}
	return {drag, true};
}

std::optional<Vec2> Window::handleNear(Vec2 position) {
	return nearest(position, [this](Vec2 point) { return dragFrom(panelAt(point), point) == TouchDrag::Handle; });
}

Vec2 Window::tapTarget(Vec2 position) {
	if((!asking_ && !usingApp()) || overOverlays(position)) return position;
	const auto takes = [this](Vec2 point) {
		for(const Panel* panel = panelAt(point); panel; panel = panel->parent_)
			if(panel->takesPress() || panel->touchDrag(localTo(*panel, point)) != TouchDrag::None) return true;
		return false;
	};
	if(takes(position)) return position;
	const Vec2 offset = nearest(position, takes).value_or(Vec2{});
	return {position.x + offset.x, position.y + offset.y};
}

/* What the gestures do */

void Window::routeTouch(const TouchPoint& point) {
	if(!std::isfinite(point.position.x) || !std::isfinite(point.position.y) || !std::isfinite(point.time)) return;
	setPointerDevice(InputDevice::Touch);
	if(!touching_) touching_ = std::make_unique<Touching>();
	Touching& touch = *touching_;
	touch.at = point.position;
	detail::TouchFound found;
	if(point.phase == TouchPhase::Began && touch.fingers.idle()) {
		touch.stopped = touch.gliding.going();
		touch.gliding.stop();
		cancelTimer(std::exchange(touch.glideTimer, 0));
		++touch.gesture;
		touch.reached = {};
		touch.start = point.position;
		touch.panned = touch.pinched = nullptr;
		found = touchFound(point.position);
	}
	for(const detail::Gesture& gesture : touch.fingers.feed(point, found)) act(gesture);
	cancelTimer(std::exchange(touch.holdTimer, 0));
	if(std::exchange(touch.tapped, false)) settleTap();
	const std::optional<double> due = touch.fingers.due();
	if(!due) return;
	touch.holdTimer = setTimer((*due - point.time) * 1000.0, [this] {
		touching_->holdTimer = 0;
		if(const std::optional<double> now = touching_->fingers.due()) // in the touches' own time
			for(const detail::Gesture& gesture : touching_->fingers.tick(*now)) act(gesture);
	});
}

void Window::act(const detail::Gesture& gesture) {
	Touching& touch = *touching_;
	switch(gesture.kind) {
	case detail::GestureKind::Tap:
		if(touch.stopped) return; // it stopped a scroll: that is all it did
		touchClick(tapTarget(gesture.position), MouseButton::Left);
		syncKeyboard(true);
		touch.tapped = true;
		return;
	case detail::GestureKind::LongPress:
		if(!touch.stopped) touchClick(gesture.position, MouseButton::Right);
		return;
	case detail::GestureKind::Pan:
		static_cast<void>(touchScroll(gesture.moved));
		return;
	case detail::GestureKind::PanEnded:
		if(touch.gliding.start(gesture.velocity, clock_->seconds()))
			touch.glideTimer = setTimer(glideStepMs, [this] { glide(); });
		return;
	case detail::GestureKind::PinchBegan:
		startPinch(gesture.position);
		return;
	case detail::GestureKind::Pinched:
		followPinch(gesture);
		return;
	case detail::GestureKind::PinchEnded:
		touch.pinched = nullptr;
		return;
	default:
		actOnHeld(gesture);
		return;
	}
}

void Window::actOnHeld(const detail::Gesture& gesture) {
	const Vec2 offset = touching_->reached;
	const Vec2 held{gesture.position.x + offset.x, gesture.position.y + offset.y};
	switch(gesture.kind) {
	case detail::GestureKind::DragBegan:
		touchButton(held, MouseButton::Left, Action::Press);
		return;
	case detail::GestureKind::Dragged:
		++touchRouting_;
		routeMouseMove(held);
		--touchRouting_;
		return;
	case detail::GestureKind::DragEnded:
		touchButton(held, MouseButton::Left, Action::Release);
		touchLeaves();
		syncKeyboard(true);
		return;
	case detail::GestureKind::DragDropped:
		cancelTouchPress();
		return;
	case detail::GestureKind::HoldLifted:
		cancelTouchPress();
		touchClick(gesture.position, MouseButton::Right);
		syncKeyboard(true);
		return;
	default:
		return;
	}
}

void Window::touchButton(Vec2 position, MouseButton button, Action action) {
	++touchRouting_;
	routeMouseMove(position);
	routeMouseButton({button, action, Mods{}, position});
	--touchRouting_;
}

void Window::touchClick(Vec2 position, MouseButton button) {
	touchButton(position, button, Action::Press);
	touchButton(position, button, Action::Release);
	touchLeaves();
}

void Window::touchLeaves() {
	++touchRouting_;
	++routing_;
	toolboxPointerMoved(nowhere);
	// While sculpting, the part last touched keeps its halo: its bar and its handles are for the next touch
	if(!sculpting_) routeCursorEnter(false);
	setHovered(nullptr);
	--touchRouting_;
	if(--routing_ == 0) runDeferred();
}

void Window::cancelTouchPress() {
	++touchRouting_;
	cancellingPress_ = true;
	if(sketching_ && sketching_->drawing && sketching_->undo()) requestLayout(); // the stroke goes
	if(sculpting_ && (sculpting_->pressed || sculpting_->erasing)) sculpting_->cancel();
	routeMouseButton({MouseButton::Left, Action::Release, Mods{}, nowhere});
	cancellingPress_ = false;
	--touchRouting_;
	touchLeaves();
}

/* Scrolling and zooming */

bool Window::panFrom(Vec2 delta) {
	Touching& touch = *touching_;
	touch.walked = touch.panned;
	while(touch.walked) {
		if(touch.walked->panContent(delta, touch.gesture)) {
			showWhileScrolled(touch.walked);
			return true;
		}
		if(touch.walked) touch.walked = touch.walked->parent_; // unless it was destroyed, and its ancestors may be too
	}
	return false;
}

bool Window::touchScroll(Vec2 moved) {
	if(asking_ || choosing_) return false; // what the question or the choice is about stays where it is
	Touching& touch = *touching_;
	++routing_;
	// The panel under the finger may have gone as it scrolled (a row of a long list): what is there now goes on
	if(!touch.panned) touch.panned = panelAt(touch.start);
	hearTouchScroll(moved);
	const bool sideways = moved.x != 0.0f && panFrom({-moved.x, 0.0f});
	const bool upDown = moved.y != 0.0f && panFrom({0.0f, -moved.y});
	if(--routing_ == 0) runDeferred();
	return sideways || upDown;
}

void Window::hearTouchScroll(Vec2 moved) {
	if(!usingApp()) return; // as a wheel's: no handler of the screen hears it
	ScrollEvent event{{moved.x / scrollStep, moved.y / scrollStep}, touching_->at};
	onScroll(event);
	Panel* const target = touching_->panned;
	if(!target) return;
	event.position = localTo(*target, event.position);
	target->onScroll(event);
}

void Window::glide() {
	Touching& touch = *touching_;
	touch.glideTimer = 0;
	const Vec2 step = touch.gliding.advance(clock_->seconds());
	const bool still = step.x == 0.0f && step.y == 0.0f;
	if(!still && !touchScroll(step)) touch.gliding.stop(); // at the end of everything
	if(touch.gliding.going()) touch.glideTimer = setTimer(glideStepMs, [this] { glide(); });
}

void Window::startPinch(Vec2 middle) {
	Touching& touch = *touching_;
	touch.start = middle;
	touch.panned = panelAt(middle);
	touch.pinched = nullptr;
	if(!usingApp()) return; // two fingers scroll then, as the wheel does
	for(Panel* panel = touch.panned; panel; panel = panel->parent_)
		if(panel->pinchContent({localTo(*panel, middle), {}, 1.0f})) {
			touch.pinched = panel;
			return;
		}
}

void Window::followPinch(const detail::Gesture& gesture) {
	Panel* const panel = touching_->pinched;
	if(!panel) {
		static_cast<void>(touchScroll(gesture.moved));
		return;
	}
	++routing_;
	static_cast<void>(panel->pinchContent({localTo(*panel, gesture.position), gesture.moved, gesture.factor}));
	if(--routing_ == 0) runDeferred();
}

void Window::forgetInTouch(const Panel& panel) noexcept {
	Touching& touch = *touching_;
	if(touch.panned == &panel) touch.panned = nullptr;
	if(touch.walked == &panel) touch.walked = nullptr;
	if(touch.pinched == &panel) touch.pinched = nullptr;
	if(touch.scrolled == &panel) touch.scrolled = nullptr; // its timer then hides nothing
	if(touch.kept && touch.kept->panel == &panel) touch.kept.reset();
}

/* The on-screen keyboard */

TextEntry Window::focusedEntry() const {
	return usingApp() && focused_ && focused_->isShown() ? focused_->textEntry() : TextEntry::None;
}

void Window::syncKeyboard(bool touched) {
	const TextEntry wanted = focusedEntry();
	if(wanted == TextEntry::None) {
		if(std::exchange(keyboard_, wanted) != wanted && native_) native_->hideKeyboard();
		return;
	}
	// A touch asks again even for the same field: the person may have hidden the keyboard
	if(!touched && (keyboard_ == TextEntry::None || keyboard_ == wanted)) return;
	keyboard_ = wanted;
	if(native_) native_->showKeyboard(wanted);
	requestFrame();
}

void Window::settleTap() {
	updateLayout(); // what has the focus may be new, and shown only once it has its place
	for(int turn = 0; turn < tapTurns && focusedEntry() == TextEntry::None; ++turn) {
		if(deferred_.empty() && secondsToNextTimer().value_or(1.0) > 0.0) break; // nothing waits for the next frame
		runTimers();
		runDeferred();
		updateLayout();
	}
	if(focusedEntry() != TextEntry::None && keyboard_ == TextEntry::None) syncKeyboard(true);
}

void Window::onScreenKeyboardHidden() {
	keyboard_ = TextEntry::None;
	requestFrame();
}

void Window::keepEntryVisible() {
	syncKeyboard(false);
	if(keyboard_ == TextEntry::None || safeArea_.bottom <= 0.0f) {
		if(touching_) touching_->kept.reset();
		if(std::exchange(lifted_, 0.0f) != 0.0f) requestLayout();
		return;
	}
	updateLayout();
	const Rect entry = focused_->textEntryArea(), &frame = focused_->frame();
	const Rect from{entry.left - frame.left, entry.top - frame.top, entry.right - frame.left, entry.bottom - frame.top};
	const Touching::Kept now{focused_, from, safeArea_};
	if(!touching_ || touching_->kept == now) return;
	touching_->kept = now;
	// How far the entry is under what may show it: more than 0 when it must go up, and its top stays in view
	const auto below = [this](float limit) {
		const Rect box = focused_->worldTransform().boundingBox(focused_->textEntryArea());
		return std::min(box.bottom + entryMargin - limit, std::max(box.top - safeArea_.top, 0.0f));
	};
	const float limit = static_cast<float>(height_) - safeArea_.bottom;
	for(Panel* panel = focused_->parent_; panel; panel = panel->parent_) {
		const float over = below(std::min(limit, panel->worldTransform().boundingBox(panel->frame_).bottom));
		if(over <= 0.0f || !panel->pans(false) || !panel->scrollBy({0.0f, over})) continue;
		updateLayout();
	}
	// What no scroll could do, the whole content does; and it comes back down once it needn't be up
	const float lifted = std::clamp(lifted_ + below(limit), 0.0f, safeArea_.bottom);
	if(std::exchange(lifted_, lifted) != lifted) requestLayout();
}

} // namespace affresco
