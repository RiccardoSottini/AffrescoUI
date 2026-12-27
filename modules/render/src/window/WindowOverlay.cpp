/// @file
/// Window: where an overlay goes next to its anchor (its placement, mirrored right to left, flipped to the
/// side with room) and kept inside the window.

#include "affresco/render/Window.hpp"

#include <algorithm>
#include <cmath>

namespace affresco {

namespace {

/// Where an overlay's top left corner goes next to its anchor.
/// @param placement Its placement.
/// @param a The anchor's frame.
/// @param size The overlay's size.
/// @param window The window's size.
/// @return The corner, before it is kept inside the window; {0, 0} for Placement::Window.
Vec2 placedAt(Placement placement, const Rect& a, Vec2 size, Vec2 window) noexcept {
	switch(placement) {
	case Placement::Below:
		return {a.left, a.bottom};
	case Placement::BelowEnd:
		return {a.right - size.x, a.bottom};
	case Placement::Above:
		return {a.left, a.top - size.y};
	case Placement::AboveEnd:
		return {a.right - size.x, a.top - size.y};
	case Placement::Right:
		return {a.right, a.top};
	case Placement::Left:
		return {a.left - size.x, a.top};
	case Placement::Center:
		return {(window.x - size.x) / 2.0f, (window.y - size.y) / 2.0f};
	case Placement::Window:
		break;
	}
	return {};
}

/// The placement on the other side of the anchor.
/// @param placement A placement.
/// @return Above for below, left for right, ...; itself for Center and Window.
Placement opposite(Placement placement) noexcept {
	switch(placement) {
	case Placement::Below:
		return Placement::Above;
	case Placement::BelowEnd:
		return Placement::AboveEnd;
	case Placement::Above:
		return Placement::Below;
	case Placement::AboveEnd:
		return Placement::BelowEnd;
	case Placement::Right:
		return Placement::Left;
	case Placement::Left:
		return Placement::Right;
	default:
		return placement;
	}
}

/// The placement at the other end of the anchor, for right to left.
/// @param placement A placement.
/// @return Below-end for below, left for right, ...; itself for Center and Window.
Placement mirrored(Placement placement) noexcept {
	switch(placement) {
	case Placement::Below:
		return Placement::BelowEnd;
	case Placement::BelowEnd:
		return Placement::Below;
	case Placement::Above:
		return Placement::AboveEnd;
	case Placement::AboveEnd:
		return Placement::Above;
	case Placement::Right:
		return Placement::Left;
	case Placement::Left:
		return Placement::Right;
	default:
		return placement;
	}
}

/// Whether an overlay that flips goes on the other side: its own has no room for it, the other more.
/// @param placement Its placement.
/// @param a The anchor's frame.
/// @param size The overlay's size.
/// @param window The window's size.
/// @return true to flip.
bool flips(Placement placement, const Rect& a, Vec2 size, Vec2 window) noexcept {
	const float below = window.y - a.bottom, right = window.x - a.right;
	switch(placement) {
	case Placement::Below:
	case Placement::BelowEnd:
		return size.y > below && a.top > below;
	case Placement::Above:
	case Placement::AboveEnd:
		return size.y > a.top && below > a.top;
	case Placement::Right:
		return size.x > right && a.left > right;
	case Placement::Left:
		return size.x > a.left && right > a.left;
	default:
		return false;
	}
}

} // namespace

void Window::showAlone(Panel* panel) {
	if(panel == &root_) panel = nullptr;
	if(panel == alone()) return;
	endAlone();
	for(Panel* on = panel; on; on = on->parent_) alonePath_.push_back(on);
	std::ranges::reverse(alonePath_);
	for(Panel* on : alonePath_) on->alone_ = true;
	invalidate(); // every panel's place is worked out again
	if(!panel || !focused_) return;
	const Panel* above = focused_;
	while(above && above != panel && !above->isOverlay()) above = above->parent_;
	if(!above) setFocus(nullptr);
}

void Window::endAlone() noexcept {
	for(Panel* on : alonePath_) on->alone_ = false;
	alonePath_.clear();
}

void Window::layoutOverlay(Panel& overlay, const Panel& parent) {
	const auto width = static_cast<float>(width_), height = static_cast<float>(height_);
	const Rect area{0.0f, 0.0f, width, height};
	const Panel* anchor = overlay.overlayAnchor_.empty() ? &parent : root_.findById(overlay.overlayAnchor_);
	if(!anchor) anchor = &parent;
	const Vec2 size{overlay.measuredWidth(width), overlay.measuredHeight(height)};
	// Right to left, it starts at the anchor's right edge, and "right" is where the text goes
	const Placement placement = overlayRightToLeft(overlay, parent) ? mirrored(overlay.placement_) : overlay.placement_;
	const Vec2 at = overlayCorner(overlay, placement, anchor->frame_, size);
	overlay.layout(overlayOrigin(overlay, at, size), area, Vec2{width, height}, parent.shown_);
}

// As the overlay will lay out: its own direction, else its parent's
bool Window::overlayRightToLeft(const Panel& overlay, const Panel& parent) const noexcept {
	return overlay.writingDirection_ == WritingDirection::RightToLeft ||
	       (overlay.writingDirection_ == WritingDirection::Locale && localeRightToLeft()) ||
	       (overlay.writingDirection_ == WritingDirection::Inherit && parent.rightToLeft_);
}

// Its children mirror as it lays out
Vec2 Window::overlayCorner(Panel& overlay, Placement placement, const Rect& anchor, Vec2 size) const {
	const Vec2 window{static_cast<float>(width_), static_cast<float>(height_)};
	const bool flipped = overlay.flip_ && flips(placement, anchor, size, window);
	if(flipped != overlay.flipped_)
		for(auto& child : overlay.children_) child->markLayoutDirty();
	overlay.flipped_ = flipped;
	return placedAt(overlay.flipped_ ? opposite(placement) : placement, anchor, size, window);
}

// Window placement measures everything from the window itself
Rect Window::overlayOrigin(const Panel& overlay, Vec2 at, Vec2 size) const {
	const auto width = static_cast<float>(width_), height = static_cast<float>(height_);
	if(overlay.placement_ == Placement::Window) return {0.0f, 0.0f, width, height};
	at.x = std::clamp(at.x, 0.0f, std::max(width - size.x, 0.0f));
	at.y = std::clamp(at.y, 0.0f, std::max(height - size.y, 0.0f));
	return {std::round(at.x), std::round(at.y), std::round(at.x) + width, std::round(at.y) + height};
}

} // namespace affresco
