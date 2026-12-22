#pragma once

/// @file
/// detail::BackdropParts: which parts with a backdrop a frame blurs what is behind for, and which it draws as their
/// colour alone.

#include "paint/Renderer.hpp"

#include <cstddef>
#include <vector>

namespace affresco {
class Panel;
}

namespace affresco::detail {

/// The panels of a frame with a backdrop (Panel::backdrop()), by whether the frame blurs what is behind them. The
/// same for a frame drawn in a region and from scratch: it depends on the panels, not on what is drawn.
struct BackdropParts {
	std::vector<const Panel*>
	    blurred;               ///< Those blurred: the first backdropLimits::maxBlurredPerFrame, in drawing order.
	std::size_t fallbacks = 0; ///< Those drawn as their colour alone.

	/// Whether the frame blurs what is behind a panel.
	/// @param panel The panel.
	/// @return true if it is one of blurred.
	[[nodiscard]] bool blurs(const Panel& panel) const noexcept;
};

/// Finds a frame's backdrops, in the order the frame draws its trees: the root tree in pre-order (a panel in flight
/// where it is in the tree), then the overlays, then the tooltip. A backdrop in a cached, translucent
/// (Panel::isComposited()) or snapshot subtree draws its colour alone, as does every backdrop when blurring is off.
/// @param frame The frame.
/// @param blur Whether the frame may blur at all: it has a canvas, and transparency is not reduced.
/// @param into Where to put them; emptied first.
void findBackdrops(const Frame& frame, bool blur, BackdropParts& into);

} // namespace affresco::detail
