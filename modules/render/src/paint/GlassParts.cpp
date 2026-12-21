/// @file
/// detail::findGlass(): a frame's glass, blurred or drawn as its tint.

#include "paint/GlassParts.hpp"

#include "affresco/render/Material.hpp"
#include "affresco/render/Panel.hpp"

#include <algorithm>

namespace affresco::detail {

namespace {

/// Adds a shown subtree's glass to the parts.
/// @param panel The subtree's root.
/// @param tinted Whether its glass draws its tint whatever the count: blurring is off, or an ancestor is composited.
/// @param into The parts.
void addGlass(const Panel& panel, bool tinted, GlassParts& into) {
	if(!panel.isShown()) return;
	tinted = tinted || panel.isComposited() || panel.isSnapshot();
	if(const MaterialLook* material = panel.material(); material && material->kind == MaterialKind::Glass) {
		if(tinted || into.blurred.size() >= maxBlurredGlass) ++into.fallbacks;
		else into.blurred.push_back(&panel);
	}
	for(const auto& child : panel.children())
		if(!child->isOverlay()) addGlass(*child, tinted, into);
}

} // namespace

bool GlassParts::blurs(const Panel& panel) const noexcept { return std::ranges::contains(blurred, &panel); }

void findGlass(const Frame& frame, bool blur, GlassParts& into) {
	into.blurred.clear();
	into.fallbacks = 0;
	addGlass(frame.root, !blur, into);
	for(const Panel* overlay : frame.overlays) addGlass(*overlay, !blur, into);
	if(frame.tooltip) addGlass(*frame.tooltip, !blur, into);
}

} // namespace affresco::detail
