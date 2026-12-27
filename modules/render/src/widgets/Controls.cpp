/// @file
/// Toggle and Slider (Controls.hpp): their input and drawing.

#include "affresco/render/Controls.hpp"
#include "affresco/render/Accessibility.hpp"
#include "affresco/render/Painter.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

namespace affresco {

namespace {

/// Where a key moves a slider's value: a step with the arrows, ten with the page keys, an end with Home and End.
/// @param key The key.
/// @param value The value.
/// @param step The step.
/// @param minimum The minimum.
/// @param maximum The maximum.
/// @return The value it asks for, or nothing for another key.
constexpr std::optional<double> keyedValue(Key key, double value, double step, double minimum,
                                           double maximum) noexcept {
	switch(key) {
	case Key::Right:
	case Key::Up:
		return value + step;
	case Key::Left:
	case Key::Down:
		return value - step;
	case Key::PageUp:
		return value + step * 10.0;
	case Key::PageDown:
		return value - step * 10.0;
	case Key::Home:
		return minimum;
	case Key::End:
		return maximum;
	default:
		return std::nullopt;
	}
}

} // namespace

/* Toggle */

Toggle::Toggle(Look look) : look_(look) {
	setColor(colors::transparent);
	setCursor(Cursor::Hand);
}

void Toggle::setChecked(bool checked) { setLook(checked_, checked); }

void Toggle::setOnColor(Color color) { setLook(onColor_, color); }

void Toggle::setOffColor(Color color) { setLook(offColor_, color); }

void Toggle::setKnobColor(Color color) { setLook(knobColor_, color); }

void Toggle::mouseButtonEvent(const MouseButtonEvent& event) {
	if(event.button == MouseButton::Left && event.action == Action::Release && bounds().contains(event.position)) {
		checked_ = !checked_;
		invalidatePaint();
		onToggled(checked_);
	}
	Panel::mouseButtonEvent(event);
}

void Toggle::paint(Painter& painter) const {
	Panel::paint(painter);
	const Rect& f = frame();

	if(look_ == Look::Checkbox) {
		// A square box at the left, as tall as the panel: a border, then the inside, then the check
		const float side = std::min(f.width(), f.height());
		const Rect box{f.left, f.top + (f.height() - side) / 2.0f, f.left + side, f.top + (f.height() + side) / 2.0f};
		painter.fillRect(box, checked_ ? onColor_ : offColor_);
		painter.fillRect({box.left + 2.0f, box.top + 2.0f, box.right - 2.0f, box.bottom - 2.0f},
		                 checked_ ? onColor_ : knobColor_);
		if(checked_) {
			const float inset = std::round(side * 0.3f);
			painter.fillRect({box.left + inset, box.top + inset, box.right - inset, box.bottom - inset}, knobColor_);
		}
		return;
	}

	painter.fillRect(f, checked_ ? onColor_ : offColor_);
	const float inset = 3.0f, knob = f.height() - 2.0f * inset;
	const float left = checked_ ? f.right - inset - knob : f.left + inset;
	painter.fillRect({left, f.top + inset, left + knob, f.bottom - inset}, knobColor_);
}

void Toggle::describeElement(AccessibleNode& node) const { node.checked = checked_; }

/* Slider */

Slider::Slider() {
	setColor(colors::transparent);
	setCursor(Cursor::Hand);
}

void Slider::setValue(double value) {
	setLook(value_, std::clamp(value, std::min(minimum_, maximum_), std::max(minimum_, maximum_)));
}

void Slider::setRange(double minimum, double maximum, double step) {
	setLook(minimum_, minimum); // the knob moves within the new range
	setLook(maximum_, maximum);
	setLook(step_, std::max(step, 0.0));
	setValue(value_);
}

void Slider::setColors(Color track, Color fill, Color knob) {
	setLook(track_, track);
	setLook(fill_, fill);
	setLook(knob_, knob);
}

void Slider::pick(float x) {
	const Rect& f = frame();
	const double t = f.width() > 0.0f ? std::clamp((x - f.left) / f.width(), 0.0f, 1.0f) : 0.0;
	change(minimum_ + t * (maximum_ - minimum_));
}

void Slider::change(double value) {
	if(step_ > 0.0) value = minimum_ + std::round((value - minimum_) / step_) * step_;
	value = std::clamp(value, std::min(minimum_, maximum_), std::max(minimum_, maximum_));
	if(value == value_) return;
	value_ = value;
	invalidatePaint();
	onValueChanged(value_);
}

void Slider::describeElement(AccessibleNode& node) const {
	node.range = AccessibleRange{value_, minimum_, maximum_, step_};
}

void Slider::keyEvent(const KeyEvent& event) {
	const double step = step_ > 0.0 ? step_ : (maximum_ - minimum_) / 100.0;
	if(event.action != Action::Release && !event.mods.alt() && !event.mods.control() && !event.mods.super())
		if(const std::optional<double> value = keyedValue(event.key, value_, step, minimum_, maximum_)) change(*value);
	Panel::keyEvent(event);
}

void Slider::mouseButtonEvent(const MouseButtonEvent& event) {
	if(event.button == MouseButton::Left) {
		dragging_ = event.action == Action::Press;
		if(dragging_) pick(event.position.x);
	}
	Panel::mouseButtonEvent(event);
}

void Slider::mouseMoveEvent(const MouseMoveEvent& event) {
	if(dragging_) pick(event.position.x);
	Panel::mouseMoveEvent(event);
}

void Slider::paint(Painter& painter) const {
	Panel::paint(painter);
	const Rect& f = frame();
	const double span = maximum_ - minimum_;
	const auto t = static_cast<float>(span != 0.0 ? (value_ - minimum_) / span : 0.0);

	// A 4 px track across the middle, filled up to a knob as tall as the panel (at most 16 px)
	const float middle = std::round(f.top + f.height() / 2.0f);
	const float knob = std::min(f.height(), 16.0f);
	const float x = std::round(f.left + t * (f.width() - knob));
	painter.fillRect({f.left, middle - 2.0f, f.right, middle + 2.0f}, track_);
	painter.fillRect({f.left, middle - 2.0f, x + knob / 2.0f, middle + 2.0f}, fill_);
	painter.fillRect({x, middle - knob / 2.0f, x + knob, middle + knob / 2.0f}, fill_);
	painter.fillRect({x + 2.0f, middle - knob / 2.0f + 2.0f, x + knob - 2.0f, middle + knob / 2.0f - 2.0f}, knob_);
}

} // namespace affresco
