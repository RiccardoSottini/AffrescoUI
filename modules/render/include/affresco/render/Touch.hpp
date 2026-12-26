#pragma once

/// @file
/// Touch: the fingers on a window, as the platform reports them, and what kind of pointer the person uses.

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
	double time = 0.0;                    ///< When, in seconds on the window's clock.
};

/// The pointer the person used last (`window.pointer` in a document).
enum class InputDevice : std::uint8_t {
	Mouse, ///< A mouse or a trackpad: it hovers and is precise.
	Touch, ///< A finger: no hover, and larger targets.
};

/// The parts of the window's edges the device covers (a notch, a home bar, the on-screen keyboard), in window units
/// (`window.safeArea` in a document).
struct SafeArea {
	float top = 0.0f;    ///< From the top.
	float right = 0.0f;  ///< From the right.
	float bottom = 0.0f; ///< From the bottom, the on-screen keyboard included while it shows.
	float left = 0.0f;   ///< From the left.
};

} // namespace affresco
