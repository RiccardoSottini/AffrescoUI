#pragma once

/// @file
/// Value widgets: Toggle (a switch or a checkbox) and Slider.

#include "affresco/render/Panel.hpp"

#include <string_view>

namespace affresco {

/// An on/off control: a click flips it. Drawn as a switch (a track with a knob) or as a checkbox.
class Toggle : public Panel {
public:
	/// How it looks.
	enum class Look {
		Switch,   ///< A track with a knob that moves to the right when on.
		Checkbox, ///< A box, filled with a check when on.
	};

	/// An off toggle with a transparent background and a hand cursor.
	/// @param look How it looks.
	explicit Toggle(Look look = Look::Switch);

	/// Sets the value, without firing onToggled.
	/// @param checked On or off.
	void setChecked(bool checked);
	/// The value.
	[[nodiscard]] bool isChecked() const noexcept { return checked_; }
	/// Its role when none was given.
	/// @return "checkbox".
	[[nodiscard]] std::string_view impliedRole() const noexcept override { return "checkbox"; }
	/// Adds its value to its element.
	/// @param node The element.
	void describeElement(AccessibleNode& node) const override;

	/// Sets the colour of the track or the check when on.
	/// @param color The colour.
	void setOnColor(Color color);
	/// Sets the colour of the track or the box when off.
	/// @param color The colour.
	void setOffColor(Color color);
	/// Sets the colour of the knob, or of the box's inside.
	/// @param color The colour.
	void setKnobColor(Color color);
	/// How it looks.
	[[nodiscard]] Look look() const noexcept { return look_; }
	/// The colour of the track or the check when on.
	[[nodiscard]] Color onColor() const noexcept { return onColor_; }
	/// The colour of the track or the box when off.
	[[nodiscard]] Color offColor() const noexcept { return offColor_; }
	/// The colour of the knob, or of the box's inside.
	[[nodiscard]] Color knobColor() const noexcept { return knobColor_; }

	Signal<bool> onToggled; ///< The user flipped it (not setChecked()).

protected:
	void mouseButtonEvent(const MouseButtonEvent& event) override;
	void paint(Painter& painter) const override;

private:
	Look look_;                       ///< See Look.
	bool checked_ = false;            ///< See isChecked().
	Color onColor_ = colors::accent;  ///< See setOnColor().
	Color offColor_ = colors::idle;   ///< See setOffColor().
	Color knobColor_ = colors::white; ///< See setKnobColor().
};

/// A value in a range, set by clicking or dragging along a track.
class Slider : public Panel {
public:
	/// A slider from 0 to 100 at 0, with a transparent background and a hand cursor.
	Slider();

	/// Sets the value, without firing onValueChanged.
	/// @param value Clamped to the range.
	void setValue(double value);
	/// The value.
	[[nodiscard]] double value() const noexcept { return value_; }
	/// The value at the left end.
	[[nodiscard]] double minimum() const noexcept { return minimum_; }
	/// The value at the right end.
	[[nodiscard]] double maximum() const noexcept { return maximum_; }
	/// The step values snap to; 0 for none.
	[[nodiscard]] double step() const noexcept { return step_; }
	/// Its role when none was given.
	/// @return "slider".
	[[nodiscard]] std::string_view impliedRole() const noexcept override { return "slider"; }
	/// Adds its value and range to its element.
	/// @param node The element.
	void describeElement(AccessibleNode& node) const override;

	/// Sets the range and the step.
	/// @param minimum The value at the left end.
	/// @param maximum The value at the right end.
	/// @param step Values snap to multiples of it from the minimum; 0 for none.
	void setRange(double minimum, double maximum, double step);

	/// Sets the colours.
	/// @param track The empty part of the track.
	/// @param fill The part before the knob.
	/// @param knob The knob.
	void setColors(Color track, Color fill, Color knob);
	/// The colour of the empty part of the track.
	[[nodiscard]] Color trackColor() const noexcept { return track_; }
	/// The colour of the part before the knob.
	[[nodiscard]] Color fillColor() const noexcept { return fill_; }
	/// The knob's colour.
	[[nodiscard]] Color knobColor() const noexcept { return knob_; }

	/// A finger drags the knob along the track, and scrolls across it.
	/// @param position Unused.
	/// @return TouchDrag::Horizontal.
	[[nodiscard]] TouchDrag touchDrag(Vec2 position) const noexcept override {
		static_cast<void>(position);
		return TouchDrag::Horizontal;
	}

	Signal<double> onValueChanged; ///< The user moved it (not setValue()).

protected:
	void mouseButtonEvent(const MouseButtonEvent& event) override;
	void mouseMoveEvent(const MouseMoveEvent& event) override;
	/// The arrows move it a step (a hundredth without one), Page Up and Down ten, Home and End to the ends.
	/// @param event The key.
	void keyEvent(const KeyEvent& event) override;
	void paint(Painter& painter) const override;

private:
	/// Sets the value from a pointer position and fires onValueChanged if it changed.
	/// @param x The pointer's x, in window units.
	void pick(float x);

	/// Snaps a value to the step and the range, sets it and fires onValueChanged if it changed.
	/// @param value The value.
	void change(double value);

	double value_ = 0.0, minimum_ = 0.0, maximum_ = 100.0, step_ = 0.0; ///< See setValue() and setRange().
	bool dragging_ = false;                                             ///< The button is held on it.
	Color track_ = colors::track;                                       ///< See setColors().
	Color fill_ = colors::accent;                                       ///< See setColors().
	Color knob_ = colors::white;                                        ///< See setColors().
};

} // namespace affresco
