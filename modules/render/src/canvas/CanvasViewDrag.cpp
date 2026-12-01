/// @file
/// @brief CanvasView: dragging the selection. The box a move or a resize makes, what Shift does to it, and snapping it
/// to the items near it, the grid and the guides.

#include "canvas/CanvasViewInternals.hpp"

#include <algorithm>
#include <cmath>

namespace affresco {
namespace {

constexpr std::size_t maximumTargets = 1024; ///< Items a drag snaps to, at most (the nearest ones are queried).
constexpr float targetPixels = 400.0f;       ///< How far around a dragged rectangle, in screen units, it looks.

/// @brief The edges a resize handle moves.
/// @param handle 0 to 7 clockwise from the top-left.
[[nodiscard]] constexpr SnapEdges edgesOf(int handle) noexcept {
	return {handle == 0 || handle == 6 || handle == 7, handle <= 2, handle >= 2 && handle <= 4,
	        handle >= 4 && handle <= 6};
}

/// @brief A box with some of its edges moved.
/// @param from The box, in world units.
/// @param delta How far the edges move.
/// @param edges The edges that move: all of them for a move.
/// @param resize Whether it is a resize, which never turns the box inside out: the moving edge stops a world unit
/// short of the other.
/// @return The box.
[[nodiscard]] Rect draggedRect(const Rect& from, Vec2 delta, const SnapEdges& edges, bool resize) noexcept {
	Rect rect = from;
	if(edges.left) rect.left += delta.x;
	if(edges.right) rect.right += delta.x;
	if(edges.top) rect.top += delta.y;
	if(edges.bottom) rect.bottom += delta.y;
	if(!resize) return rect;
	if(edges.left) rect.left = std::min(rect.left, rect.right - 1.0f);
	if(edges.right) rect.right = std::max(rect.right, rect.left + 1.0f);
	if(edges.top) rect.top = std::min(rect.top, rect.bottom - 1.0f);
	if(edges.bottom) rect.bottom = std::max(rect.bottom, rect.top + 1.0f);
	return rect;
}

/// @brief A box resized by a corner with its proportions kept, as Shift does: both sides grow by the larger of their
/// two factors, from the corner that stays.
/// @param from The box at the press.
/// @param rect The box the pointer made.
/// @param edges The edges that move: one across and one down (a corner).
/// @return The box.
[[nodiscard]] Rect proportional(const Rect& from, const Rect& rect, const SnapEdges& edges) noexcept {
	if(from.width() <= 0.0f || from.height() <= 0.0f) return rect;
	const float factor = std::max(rect.width() / from.width(), rect.height() / from.height());
	const float width = from.width() * factor, height = from.height() * factor;
	Rect kept = rect;
	if(edges.left) kept.left = rect.right - width;
	else kept.right = rect.left + width;
	if(edges.top) kept.top = rect.bottom - height;
	else kept.bottom = rect.top + height;
	return kept;
}

/// @brief What Shift held at the press does to a drag.
struct ShiftDrag {
	bool locked = false;    ///< A move stays on the axis it went furthest along.
	bool keepShape = false; ///< A corner resize keeps its proportions.
};

/// @brief What Shift does to a drag: a move keeps to one axis, a corner resize keeps its proportions.
/// @param shift Whether Shift was held at the press.
/// @param move Whether the drag moves the selection.
/// @param resize Whether it resizes it.
/// @param edges The edges a resize moves.
/// @return What it does.
[[nodiscard]] ShiftDrag shiftDrag(bool shift, bool move, bool resize, const SnapEdges& edges) noexcept {
	const bool corner = (edges.left || edges.right) && (edges.top || edges.bottom);
	return {shift && move, shift && resize && corner};
}

/// @brief The box a drag makes before snapping, with what Shift does to it.
/// @param from The box at the press.
/// @param delta How far the pointer went, in world units.
/// @param edges The edges that move.
/// @param resize Whether it is a resize.
/// @param shift What Shift does.
/// @return The box.
[[nodiscard]] Rect shapedRect(const Rect& from, Vec2 delta, const SnapEdges& edges, bool resize,
                              ShiftDrag shift) noexcept {
	const bool alongX = std::abs(delta.x) >= std::abs(delta.y);
	const Vec2 moved = shift.locked ? Vec2{alongX ? delta.x : 0.0f, alongX ? 0.0f : delta.y} : delta;
	const Rect rect = draggedRect(from, moved, edges, resize);
	return shift.keepShape ? proportional(from, rect, edges) : rect;
}

/// @brief A snapped box with the axis a Shift move holds still put back where it was.
/// @param snapped The snapped box.
/// @param unsnapped The box before snapping.
/// @param delta How far the pointer went: the axis it went less far along is held still.
/// @return The box.
[[nodiscard]] Rect onOneAxis(Rect snapped, const Rect& unsnapped, Vec2 delta) noexcept {
	if(std::abs(delta.x) >= std::abs(delta.y)) {
		snapped.top = unsnapped.top;
		snapped.bottom = unsnapped.bottom;
	} else {
		snapped.left = unsnapped.left;
		snapped.right = unsnapped.right;
	}
	return snapped;
}

} // namespace

void CanvasView::dragItems(Vec2 position) {
	const Vec2 delta{(position.x - pressedAt_.x) / camera_.zoom, (position.y - pressedAt_.y) / camera_.zoom};
	const SnapEdges edges = gesture_ == Gesture::move ? SnapEdges{} : edgesOf(handle_);
	// Shift held at the press keeps a corner resize's proportions, and a move to the axis it went furthest along
	const ShiftDrag shift = shiftDrag(additive_, gesture_ == Gesture::move, gesture_ == Gesture::resize, edges);
	const Rect rect = shapedRect(from_, delta, edges, gesture_ == Gesture::resize, shift);
	internals_->lines = {};
	internals_->gaps = {};
	to_ = rect;
	if(!snap_ || shift.keepShape) return; // a snap would change the proportions
	const SnapTargets snapTargets{grid_, guides_.vertical, guides_.horizontal, snapTargetsNear(rect)};
	const float tolerance = canvas::snapPixels / camera_.zoom;
	const SnapResult result = gesture_ == Gesture::move ? snapMove(rect, snapTargets, tolerance)
	                                                    : snapResize(rect, edges, snapTargets, tolerance);
	to_ = shift.locked ? onOneAxis(result.rect, rect, delta) : result.rect; // the axis held still stays still
	internals_->lines = result.lines;
	internals_->gaps = result.gaps;
}

// Targets: the unselected items near the box (the nearest maximumTargets), and the unselected children
const std::vector<Rect>& CanvasView::snapTargetsNear(const Rect& rect) {
	auto& targets = internals_->rects;
	targets.clear();
	const float margin = targetPixels / camera_.zoom;
	internals_->index.query({rect.left - margin, rect.top - margin, rect.right + margin, rect.bottom + margin},
	                        internals_->found);
	for(const std::uint32_t index : internals_->found) {
		if(targets.size() >= maximumTargets) break;
		if(!isSelected(model_->item(index).id)) targets.push_back(internals_->bounds[index]);
	}
	for(const auto& child : children())
		if(targets.size() < maximumTargets && !isSelected(child->id()) && child->resolvedSize().x > 0.0f)
			targets.push_back(worldBoundsOf(*child));
	return targets;
}

} // namespace affresco
