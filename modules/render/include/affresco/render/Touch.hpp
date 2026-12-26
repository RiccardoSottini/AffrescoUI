#pragma once

/// @file
/// Touch: the fingers on a window, as the platform reports them, what a finger does to the panel under it, and what
/// the window tells its content about the device: its kind, the pointer used, and the parts of the window it covers.

#include "affresco/render/Geometry.hpp"

#include <cstdint>

namespace affresco {

/// What a finger did.
enum class TouchPhase : std::uint8_t {
	Began,     ///< It touched the window.
	Moved,     ///< It moved.
	Ended,     ///< It was lifted.
	Cancelled, ///< The system took it (a call, a gesture of its own): nothing it was doing happens.
};

/// One finger's change, in the window's units.
struct TouchPoint {
	std::int64_t id = 0;                  ///< The finger, the same from Began to Ended.
	TouchPhase phase = TouchPhase::Began; ///< What it did.
	Vec2 position{};                      ///< Where it is.
	double time = 0.0;                    ///< When, in seconds; only the differences matter.
};

/// The pointer the person used last (`window.pointer` in a document).
enum class InputDevice : std::uint8_t {
	Mouse, ///< A mouse or a trackpad: it hovers and is precise.
	Touch, ///< A finger: no hover, and larger targets.
};

/// The kind of device a window is shown on (`window.device` in a document).
enum class DeviceKind : std::uint8_t {
	Desktop, ///< A computer: its main pointer is precise.
	Tablet,  ///< A device used with the fingers, its shorter side 600 units or more.
	Phone,   ///< A device used with the fingers, its shorter side under 600 units.
};

/// What a finger that moves does to the panel it touched (Panel::touchDrag()). A finger that doesn't move taps it,
/// whatever this says.
enum class TouchDrag : std::uint8_t {
	None,       ///< It scrolls what is under it.
	Horizontal, ///< Sideways it drags, as the mouse with its button held; up or down it scrolls.
	Vertical,   ///< Up or down it drags; sideways it scrolls.
	Any,        ///< It drags, whichever way it goes.
	Handle,     ///< It drags, and takes hold from touchReach units around: a thin part (a divider).
	Held,       ///< The panel is pressed as soon as the finger touches it, until it is lifted: a button held down.
	AfterHold,  ///< It scrolls, but once it has rested touchHoldSeconds it holds the panel, and then it drags.
};

inline constexpr double touchHoldSeconds = 0.45; ///< How long a finger rests before it is a long press.
inline constexpr float touchSlop = 10.0f;  ///< How far a finger may wander, in window units, and still be at rest.
inline constexpr float touchReach = 12.0f; ///< How far from a finger, in window units, a small target still gets it.

/// Two fingers moving on a panel (Panel::pinchContent()): what they did since the last one.
struct PinchEvent {
	Vec2 position{};     ///< The middle of the two fingers now, in the panel's layout space.
	Vec2 moved{};        ///< How far the middle moved, in window units.
	float factor = 1.0f; ///< How much further apart they are: more than 1 zooms in. More than 0 and finite.
};

/// What a panel that has the focus takes from an on-screen keyboard (Panel::textEntry()).
enum class TextEntry : std::uint8_t {
	None,     ///< No text: no keyboard shows for it.
	Line,     ///< A line of text.
	Lines,    ///< Text of several lines.
	Code,     ///< Text no keyboard should correct: code, a terminal.
	Number,   ///< Digits.
	Password, ///< A secret: the keyboard neither shows, corrects nor learns it.
};

/// The parts of the window's edges the device covers (a notch, a home bar, the on-screen keyboard), in window units
/// (`window.safeArea` in a document).
struct SafeArea {
	float top = 0.0f;    ///< From the top.
	float right = 0.0f;  ///< From the right.
	float bottom = 0.0f; ///< From the bottom, the on-screen keyboard included while it shows.
	float left = 0.0f;   ///< From the left.

	/// Equal when every member is equal.
	friend bool operator==(const SafeArea&, const SafeArea&) = default;
};

} // namespace affresco
