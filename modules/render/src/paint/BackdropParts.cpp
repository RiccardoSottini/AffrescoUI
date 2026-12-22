/// @file
/// detail::findBackdrops(): a frame's backdrops, blurred or drawn as their colour alone.

#include "paint/BackdropParts.hpp"

#include "affresco/render/Backdrop.hpp"
#include "affresco/render/Panel.hpp"

#include <algorithm>

namespace affresco::detail {

namespace {

/// Adds a shown subtree's backdrops to the parts.
/// @param panel The subtree's root.
/// @param plain Whether its backdrops draw their colour alone whatever the count: blurring is off, or an ancestor is
/// composited.
/// @param into The parts.
void addBackdrops(const Panel& panel, bool plain, BackdropParts& into) {
	if(!panel.isShown()) return;
	plain = plain || panel.isComposited() || panel.isSnapshot();
	if(panel.backdrop()) {
		if(plain || into.blurred.size() >= backdropLimits::maxBlurredPerFrame) ++into.fallbacks;
		else into.blurred.push_back(&panel);
	}
	for(const auto& child : panel.children())
		if(!child->isOverlay()) addBackdrops(*child, plain, into);
}

} // namespace

bool BackdropParts::blurs(const Panel& panel) const noexcept { return std::ranges::contains(blurred, &panel); }

void findBackdrops(const Frame& frame, bool blur, BackdropParts& into) {
	into.blurred.clear();
	into.fallbacks = 0;
	addBackdrops(frame.root, !blur, into);
	for(const Panel* overlay : frame.overlays) addBackdrops(*overlay, !blur, into);
	if(frame.tooltip) addBackdrops(*frame.tooltip, !blur, into);
}

} // namespace affresco::detail
