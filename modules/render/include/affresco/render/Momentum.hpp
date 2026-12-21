#pragma once

/// @file
/// Momentum: how a draggable part moves in the hand (Panel::setMomentum()). A drag carries it on a spring, a flick
/// throws it, and its moves settle on the same spring (Carry, Morph). The spring is one of a few named feels.

#include <cstdint>

namespace affresco {

/// The spring a part with momentum moves on, by its feel. Each is a damped spring of fixed values (src/physics).
enum class DragSpring : std::uint8_t {
	Smooth, ///< The default: settles quickly with barely any overshoot.
	Gentle, ///< Slow and soft: the part feels heavier, trails the pointer further and a flick goes less far.
	Snappy, ///< Quick and tight: the part follows the pointer closely and stops fast.
	Bouncy  ///< Lively: the part overshoots and bounces before it settles.
};

/// A draggable part's momentum: carried on its spring while dragged, thrown by a flick, landing on its spring.
struct Momentum {
	DragSpring spring = DragSpring::Smooth; ///< The spring it moves on.

	/// Equal when every member is equal.
	friend bool operator==(const Momentum&, const Momentum&) = default;
};

} // namespace affresco
