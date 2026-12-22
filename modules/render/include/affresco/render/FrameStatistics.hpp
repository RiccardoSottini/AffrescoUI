#pragma once

/// @file
/// FrameStatistics: what a window's last frame cost, for an inspector.

#include <cstddef>
#include <cstdint>

namespace affresco {

/// What a window's last frame cost: read with Window::frameStatistics().
struct FrameStatistics {
	std::uint64_t frames = 0;     ///< Frames laid out (and drawn, unless headless) since the window opened.
	double frameMilliseconds = 0; ///< How long the last one took to lay out, draw and hand to the display.
	std::size_t drawCalls = 0;    ///< How many draw calls it made (0 for a headless window).

	// Backdrops (Panel::setBackdrop()): 0 until a renderer draws one
	std::size_t backdropPasses = 0;    ///< Parts it blurred what is behind for (at most 8 a frame).
	std::size_t backdropPixels = 0;    ///< Pixels of the window it copied from behind them to blur them.
	std::size_t backdropFallbacks = 0; ///< Parts with a backdrop it drew as their colour alone (past the limit, ...).
};

} // namespace affresco
