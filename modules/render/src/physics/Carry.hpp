#pragma once

/// @file
/// Carry::Impl: the state of a window's carry (affresco/render/Carry.hpp). A seam for now: it carries nothing.

#include "affresco/render/Carry.hpp"

namespace affresco {

/// What a window's Carry keeps between the calls. Main thread only.
struct Carry::Impl {
	/// Creates the state of a window's carry.
	/// @param owner The window; it owns the carry, which never outlives it.
	explicit Impl(Window& owner) noexcept : window(owner) {}

	Window& window;               ///< The window carried in; it outlives the carry.
	CarryStatistics statistics{}; ///< See Carry::statistics().
};

} // namespace affresco
