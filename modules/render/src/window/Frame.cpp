/// @file
/// Window::setFrame(): the frame a host draws around a part cut out of an app; detail::FrameBar, the bar it shows
/// across the window's top, and what its grip, its controls and its keys do. Where the frame comes in the routing of
/// input is WindowInput.cpp's; where the window is and whether it stays on top, WindowPlacement.cpp's.

#include "Frame.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco {

namespace {

constexpr float barHeight = 22.0f;             ///< The bar's height.
constexpr float controlWidth = 26.0f;          ///< A control's width at the bar's right.
constexpr float gripInset = 6.0f;              ///< The room before the grip's icon.
constexpr int modifierBits = 0x000F;           ///< Shift, Control, Alt and Super (Mods::bits).
constexpr Color ink = Color::hex(0x111827);    ///< The bar's colour, as the Toolbox's text.
constexpr Color lifted = Color::hex(0x374151); ///< A control's colour while on (the pin, the window on top).

/// Whether the platform's command modifier, with Shift or without, and no other, is held: Cmd on macOS, else Ctrl.
/// @param mods The modifiers.
/// @param shift Whether Shift must be held too.
/// @return true if they are.
constexpr bool command(Mods mods, bool shift) noexcept {
#ifdef __APPLE__
	constexpr int key = 0x0008;
#else
	constexpr int key = 0x0002;
#endif
	return (mods.bits & modifierBits) == (shift ? key | 0x0001 : key);
}

/// Adds a control to the bar: an icon button with a name and the key that runs it.
/// @param bar The bar.
/// @param role Its accessible role.
/// @param name Its accessible name.
/// @param icon Its glyph's name in the window's fonts.
/// @param key The key that runs it, as said to the person; empty for none.
/// @return It.
Label& addControl(Panel& bar, const char* role, const char* name, const char* icon, const std::string& key) {
	auto& control = bar.add<Label>();
	control.setAccessibleRole(role);
	control.setAccessibleLabel(name);
	if(!key.empty()) control.setAccessibleDescription("Key " + key);
	control.setIcon(icon);
	control.setTextColor(colors::white);
	control.setAlignment(Align::Center, Align::Center);
	control.setCursor(Cursor::Hand);
	return control;
}

/// The command modifier's name, as the platform writes it.
/// @return "Cmd" on macOS, else "Ctrl".
std::string_view commandName() {
#ifdef __APPLE__
	return "Cmd";
#else
	return "Ctrl";
#endif
}

} // namespace

/* What it draws */

detail::FrameBar::FrameBar(const FrameOptions& options) : grip_(&add<Label>()) {
	setColor(ink);
	setAccessibleRole("toolbar");
	setAccessibleLabel(options.title.empty() ? std::string("Frame") : options.title);
	grip_->setAccessibleLabel(options.title);
	grip_->setAccessibleDescription("Drag to move the window");
	grip_->setTextColor(colors::white);
	grip_->setAlignment(Align::Start, Align::Center);
	grip_->setWrap(false);
	// The glyph is an icon run, as the Toolbox's: a text glyph would need it in every app's font
	std::vector<TextRun> runs;
	if(!options.icon.empty()) {
		TextRun icon;
		icon.icon = options.icon;
		runs.push_back(std::move(icon));
	}
	TextRun title;
	title.text = codepointsOf((runs.empty() ? "" : " ") + options.title);
	runs.push_back(std::move(title));
	grip_->setRuns(std::move(runs));
	if(options.pin) pin_ = &addControl(*this, "switch", "Keep on top", "pin", "");
	if(options.openApplication)
		open_ = &addControl(*this, "button", "Open the app", "app-window", std::string(commandName()) + "+Shift+O");
	if(options.close) close_ = &addControl(*this, "button", "Close", "x", std::string(commandName()) + "+W");
	markPinned(options.pinned);
}

Rect detail::FrameBar::place(Vec2 window) {
	float right = window.x;
	for(Label* control : {close_, open_, pin_}) {
		if(!control) continue;
		right -= controlWidth;
		control->setPosition(px(right), px(0.0f));
		control->setSize(px(controlWidth), px(barHeight));
	}
	grip_->setPosition(px(gripInset), px(0.0f));
	grip_->setSize(px(std::max(right - gripInset, 0.0f)), px(barHeight));
	setSize(px(window.x), px(barHeight));
	return Rect{0.0f, 0.0f, window.x, std::min(barHeight, window.y)};
}

void detail::FrameBar::markPinned(bool pinned) {
	if(!pin_) return;
	pin_->setIcon(pinned ? "pin" : "pin-off");
	pin_->setColor(pinned ? lifted : colors::transparent);
	AccessibleState state;
	state.selected = pinned;
	pin_->setAccessibleState(state);
}

std::optional<detail::FrameControl> detail::FrameBar::controlOf(const Panel* panel) const noexcept {
	for(; panel; panel = panel->parent()) {
		if(panel == pin_) return FrameControl::Pin;
		if(panel == open_) return FrameControl::Open;
		if(panel == close_) return FrameControl::Close;
		if(panel == this || panel == grip_) return FrameControl::Grip; // the bar's empty room is grip too
	}
	return std::nullopt;
}

/* The frame */

void Window::setFrame(const std::optional<FrameOptions>& frame) {
	if(!frame) {
		frame_.reset();
		requestLayout();
		return;
	}
	auto framing = std::make_unique<Framing>();
	framing->options = *frame;
	framing->bar = std::make_unique<detail::FrameBar>(framing->options);
	framing->bar->attachTo(this);
	frame_ = std::move(framing);
	setFloating(frame->pinned); // marks the pin toggle too
	requestLayout();
}

Panel* Window::frameBar() const noexcept { return frame_ ? frame_->bar.get() : nullptr; }

void Window::layoutFrame() {
	if(!frame_) return;
	Framing& framing = *frame_;
	framing.area = {};
	if(!pickLayerVisible_) return;
	const Vec2 size{static_cast<float>(width_), static_cast<float>(height_)};
	framing.area = framing.bar->place(size);
	framing.bar->layout(framing.area, Rect{0.0f, 0.0f, size.x, size.y}, size, true);
	// It takes presses wherever it is laid out: the pointer that presses is in the window, so it shows
	if(pointerIn_ || windowFocused_ || framing.dragging) drawn_.push_back(framing.bar.get());
}

void Window::frameShowing(std::optional<bool> pointerInside, std::optional<bool> focused) {
	const bool shown = pointerIn_ || windowFocused_;
	if(pointerInside) pointerIn_ = *pointerInside;
	if(focused) windowFocused_ = *focused;
	if(frame_ && shown != (pointerIn_ || windowFocused_)) requestLayout();
}

/* Its input */

bool Window::overFrame(Vec2 point) const noexcept { return frame_ && frame_->area.contains(point); }

bool Window::frameKey(const KeyEvent& event) {
	if(!frame_) return false;
	Framing& framing = *frame_;
	const bool press = event.action == Action::Press;
	if(framing.heldKey == event.key) {
		if(!press) { // the repeats and the release of a key it took
			if(event.action == Action::Release) framing.heldKey.reset();
			takeKey();
			return true;
		}
		framing.heldKey.reset(); // its release went elsewhere
	}
	if(!press || !routingOwnPress()) return false; // a key pressed for a screen never runs the host's frame
	std::function<void()> run;
	if(event.key == Key::W && command(event.mods, false)) run = framing.options.close;
	else if(event.key == Key::O && command(event.mods, true)) run = framing.options.openApplication;
	if(!run) return false;
	framing.heldKey = event.key;
	takeKey();
	run(); // a copy: it may take the frame away
	return true;
}

// A press inside the bar reaches nothing under it, and nor does its release. On the grip it starts moving the
// window; on a control, the click runs it when it ends there, from the person's own press
bool Window::frameButton(const MouseButtonEvent& event) {
	if(!frame_) return false;
	Framing& framing = *frame_;
	const bool over = overFrame(event.position);
	if(event.button != MouseButton::Left) return over && !asking_;
	const std::optional<detail::FrameControl> on =
	    over ? framing.bar->controlOf(framing.bar->hitTest(event.position)) : std::nullopt;
	if(event.action == Action::Press) {
		if(!over || asking_) return false; // the question is above the frame, but a drag begun before it ends here
		framing.pressed = true;
		framing.pressedOn = on;
		framing.dragging = on == detail::FrameControl::Grip && routingOwnPress();
		framing.grabbedAt = event.position;
		return true;
	}
	if(event.action != Action::Release || !std::exchange(framing.pressed, false)) return false;
	if(std::exchange(framing.dragging, false)) requestLayout(); // shown while dragged: maybe no longer
	const std::optional<detail::FrameControl> pressedOn = std::exchange(framing.pressedOn, std::nullopt);
	if(routingOwnPress() && pressedOn && on == pressedOn) framing.run(*pressedOn, *this);
	return true;
}

void Window::Framing::run(detail::FrameControl control, Window& window) const {
	switch(control) {
	case detail::FrameControl::Pin: {
		const bool pin = !pinned;
		const std::function<void(bool)> told = options.pin;
		window.setFloating(pin); // which marks the toggle
		if(told) told(pin);
		break;
	}
	case detail::FrameControl::Open:
		if(const std::function<void()> open = options.openApplication) open();
		break;
	case detail::FrameControl::Close:
		if(const std::function<void()> close = options.close) close();
		break;
	case detail::FrameControl::Grip:
		break;
	}
}

bool Window::overlaysKey(const KeyEvent& event) { return frameKey(event) || toolboxKey(event); }

bool Window::overlaysButton(const MouseButtonEvent& event) {
	return frameButton(event) || (!asking_ && toolboxButton(event));
}

bool Window::overOverlays(Vec2 point) const noexcept { return overToolbox(point) || overFrame(point); }

bool Window::frameDragged(Vec2 position) {
	if(!frame_ || !frame_->dragging) return false;
	// The window moves under the pointer, so the pointer stays where it took the grip, in window coordinates
	const Vec2 by{position.x - frame_->grabbedAt.x, position.y - frame_->grabbedAt.y};
	if(by.x != 0.0f || by.y != 0.0f) {
		const Vec2 from = this->position();
		setPosition({from.x + by.x, from.y + by.y});
	}
	return true;
}

} // namespace affresco
