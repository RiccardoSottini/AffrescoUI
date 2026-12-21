#pragma once

/// @file
/// detail::GlassParts: which glass a frame blurs what is behind for, and which it draws as its tint.

#include "paint/Renderer.hpp"

#include <cstddef>
#include <vector>

namespace affresco {
class Panel;
}

namespace affresco::detail {

/// The most glass parts a frame blurs what is behind for; the ones past it draw their tint.
inline constexpr std::size_t maxBlurredGlass = 8;

/// The panels of a frame whose material is glass (Panel::material()), by whether the frame blurs what is behind
/// them. The same for a frame drawn in a region and from scratch: it depends on the panels, not on what is drawn.
struct GlassParts {
	std::vector<const Panel*> blurred; ///< Those blurred: the first maxBlurredGlass that may be, in drawing order.
	std::size_t fallbacks = 0;         ///< Those drawn as their tint.

	/// Whether the frame blurs what is behind a panel's glass.
	/// @param panel The panel.
	/// @return true if it is one of blurred.
	[[nodiscard]] bool blurs(const Panel& panel) const noexcept;
};

/// Finds a frame's glass, in the order the frame draws its trees: the root tree in pre-order (a panel in flight where
/// it is in the tree), then the overlays, then the tooltip. Glass in a cached, translucent (Panel::isComposited())
/// or snapshot subtree draws its tint, as does all glass when blurring is off.
/// @param frame The frame.
/// @param blur Whether the frame may blur at all: it has a canvas, and transparency is not reduced.
/// @param into Where to put them; emptied first.
void findGlass(const Frame& frame, bool blur, GlassParts& into);

} // namespace affresco::detail
