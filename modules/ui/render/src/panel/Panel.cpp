/// @file
/// Panel (Panel.hpp): its children, its properties, hit testing, transforms and painting; the layout is in
/// PanelLayout.cpp.

#include "affresco/render/Panel.hpp"
#include "affresco/render/Morph.hpp"
#include "affresco/render/Painter.hpp"
#include "affresco/render/Window.hpp"

#include "paint/PaintRecorder.hpp"
#include "paint/RetainedGeometry.hpp"
#include "panel/ChildMarks.hpp"
#include "panel/PanelEdges.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <exception>
#include <new>
#include <ranges>
#include <span>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace affresco {

using panel::edgeBit;
using panel::index;

Panel& Panel::addChild(std::unique_ptr<Panel> child) {
	Panel& ref = *child;
	adopt(std::move(child));
	return ref;
}

// Out of line, like the destructor: the geometry it owns is a type only the renderer and this file see
Panel::Panel() = default;

Panel::~Panel() {
	if(window_) window_->forget(*this); // no dangling focus/hover/capture pointers
}

Panel& Panel::replaceChild(std::size_t index, std::unique_ptr<Panel> child) {
	std::unique_ptr<Panel>& slot = children_.at(index);
	unlist({&slot, 1});
	child->parent_ = this;
	child->attachTo(window_);
	slot = std::move(child);
	edited(index, slot.get());
	treeChanged();
	invalidate();
	return *children_[index];
}

Panel& Panel::insertChild(std::size_t index, std::unique_ptr<Panel> child) {
	if(index > children_.size()) throw std::out_of_range("Panel::insertChild: past the end");
	Panel& ref = *child;
	child->parent_ = this;
	child->attachTo(window_);
	children_.insert(children_.begin() + static_cast<std::ptrdiff_t>(index), std::move(child));
	edited(index, &ref);
	treeChanged();
	invalidate();
	return ref;
}

namespace {

/// Tells a window to forget a panel and every panel inside it (focus, hover, capture), as they leave it.
/// @param panel The panel.
/// @param forget Forgets one panel (Window::forget).
template <typename Forget> void forgetAll(const Panel& panel, const Forget& forget) {
	forget(panel);
	for(const auto& child : panel.children()) forgetAll(*child, forget);
}

} // namespace

std::unique_ptr<Panel> Panel::takeChild(std::size_t index) {
	if(index >= children_.size()) throw std::out_of_range("Panel::takeChild: no such child");
	unlist({&children_[index], 1});
	edited(index, nullptr);
	std::unique_ptr<Panel> child = std::move(children_[index]);
	children_.erase(children_.begin() + static_cast<std::ptrdiff_t>(index));
	if(window_) forgetAll(*child, [this](const Panel& panel) { window_->forget(panel); });
	child->parent_ = nullptr;
	child->attachTo(nullptr);
	treeChanged();
	invalidate();
	return child;
}

void Panel::reorderChildren(std::size_t first, std::vector<std::size_t> order) {
	const std::size_t count = children_.size() > first ? children_.size() - first : 0U;
	if(order.size() != count) throw std::invalid_argument("Panel::reorderChildren: not every child is placed");
	std::vector<bool> placed(count, false); // checked before anything moves
	for(const std::size_t from : order) {
		if(from < first || from >= children_.size() || placed[from - first])
			throw std::invalid_argument("Panel::reorderChildren: not a permutation");
		placed[from - first] = true;
	}
	std::vector<std::unique_ptr<Panel>> moved(count);
	for(std::size_t i = 0; i < count; ++i) moved[i] = std::move(children_[order[i]]);
	for(std::size_t i = 0; i < count; ++i) children_[first + i] = std::move(moved[i]);
	edited(first, nullptr);
	treeChanged(); // the first panel of an id, depth first, may be another one now
	invalidate();
}

void Panel::removeChildren(std::size_t from) {
	if(from >= children_.size()) return;
	unlist(std::span(children_).subspan(from));
	edited(from, nullptr);
	children_.erase(children_.begin() + static_cast<std::ptrdiff_t>(from), children_.end());
	treeChanged();
	invalidate();
}

void Panel::moveChild(std::size_t from, std::size_t to) {
	if(from >= children_.size() || to >= children_.size()) throw std::out_of_range("Panel::moveChild: no such child");
	if(from == to) return;
	std::unique_ptr<Panel> child = std::move(children_[from]);
	children_.erase(children_.begin() + static_cast<std::ptrdiff_t>(from));
	children_.insert(children_.begin() + static_cast<std::ptrdiff_t>(to), std::move(child));
	edited(std::min(from, to), nullptr);
	treeChanged(); // the first panel of an id, depth first, may be another one now
	invalidate();
}

Panel* Panel::findById(std::string_view id) noexcept {
	if(id_ == id) return this;
	for(auto& child : children_)
		if(Panel* found = child->findById(id)) return found;
	return nullptr;
}

void Panel::adopt(std::unique_ptr<Panel> child) {
	child->parent_ = this;
	child->attachTo(window_);
	children_.push_back(std::move(child));
	edited(children_.size() - 1U, children_.back().get());
	treeChanged();
	invalidate();
}

void Panel::attachTo(Window* window) noexcept {
	window_ = window;
	for(auto& child : children_) child->attachTo(window);
}

void Panel::setId(std::string id) { id_ = std::move(id); }

void Panel::treeChanged() noexcept {
	if(window_) ++window_->treeGeneration_;
}

void Panel::invalidate() noexcept {
	measured_.reset();
	// A container sized by its children changes size with them: measured again, and placed again by its own parent
	if(!window_ || !window_->layingOut_)
		for(Panel* ancestor = parent_; ancestor && ancestor->fitsChildren(); ancestor = ancestor->parent_) {
			ancestor->measured_.reset();
			ancestor->layoutDirty_ = true;
			if(ancestor->parent_) ancestor->parent_->list(*ancestor);
		}
	markLayoutDirty();
	markPaintDirty();
	if(window_) window_->requestLayout();
}

void Panel::invalidatePaint() noexcept {
	markPaintDirty();
	if(window_) window_->requestFrame();
}

void Panel::markPaintDirty() noexcept {
	paintStale_ = true;
	for(Panel* ancestor = parent_; ancestor && !ancestor->paintBelow_; ancestor = ancestor->parent_)
		ancestor->paintBelow_ = true;
}

// As a descendant's change: the renderer visits it, and records it again only if its record depends on what changed
void Panel::markPresentation() noexcept {
	for(Panel* panel = this; panel && !panel->paintBelow_; panel = panel->parent_) panel->paintBelow_ = true;
}

// Ancestors already marked have theirs marked too, and are listed in their parents: the walk stops at the first one,
// once this side of it is listed
void Panel::markLayoutDirty() noexcept {
	layoutDirty_ = true;
	for(Panel* panel = this; panel->parent_; panel = panel->parent_) {
		Panel& parent = *panel->parent_;
		parent.list(*panel);
		if(parent.layoutBelow_) break;
		parent.layoutBelow_ = true;
	}
}

/* Marks (see detail::ChildMarks) */

// A child laid out before that changes may measure differently: a stack can't continue its arrange then. One that
// fails to be listed (no memory) makes the next walk read every child, which lists again
void Panel::list(Panel& child) noexcept {
	if(!marks_) return;
	detail::ChildMarks& marks = *marks_;
	if(child.layoutDirty_ && child.layoutPass_ != 0) marks.childChanged = true;
	if(child.listed_) return;
	try {
		marks.listed.push_back(&child);
		child.listed_ = true;
	} catch(const std::exception&) {
		marks.lost = true;
	}
}

// Leaving children are flagged, then taken out of both lists in one pass each, so taking many is linear
void Panel::unlist(std::span<const std::unique_ptr<Panel>> leaving) noexcept {
	if(!marks_) return;
	detail::ChildMarks& marks = *marks_;
	bool anyListed = false;
	for(const auto& child : leaving) {
		if(child->countsOverlay_) --marks.overlays;
		if(child->countsAnchor_) --marks.anchors;
		child->countsOverlay_ = child->countsAnchor_ = false;
		anyListed = anyListed || child->listed_;
		child->leaving_ = true;
	}
	const auto left = [](const Panel* panel) { return panel && panel->leaving_; };
	if(anyListed) std::erase_if(marks.listed, left);
	std::ranges::replace_if(marks.visiting, left, nullptr); // a walk under way skips them
	for(const auto& child : leaving) child->leaving_ = child->listed_ = false;
}

// The edit counts from where it happened: the children before it are the ones the last arrange placed
void Panel::edited(std::size_t index, Panel* came) {
	if(!marks_) return;
	detail::ChildMarks& marks = *marks_;
	marks.lowestEdit = std::min(marks.lowestEdit, index);
	if(!came || came->listed_) return;
	try {
		marks.listed.push_back(came);
		came->listed_ = true;
	} catch(const std::bad_alloc&) {
		marks.lost = true;
	}
}

void Panel::recount(Panel& child) noexcept {
	detail::ChildMarks& marks = *marks_;
	const bool overlay = child.isOverlay() || child.overlaysBelow_;
	if(overlay != child.countsOverlay_) {
		if(overlay) ++marks.overlays;
		else --marks.overlays;
		child.countsOverlay_ = overlay;
	}
	if(child.anchorsBelow_ != child.countsAnchor_) {
		if(child.anchorsBelow_) ++marks.anchors;
		else --marks.anchors;
		child.countsAnchor_ = child.anchorsBelow_;
	}
}

/* Position */

void Panel::setPosition(Length x, Length y) {
	setProperty(x_, x);
	setProperty(y_, y);
}

void Panel::setX(Length x) { setProperty(x_, x); }

void Panel::setY(Length y) { setProperty(y_, y); }

Vec2 Panel::relativePosition() const noexcept {
	if(!parent_) return {bounds_.left, bounds_.top};
	return {bounds_.left - parent_->bounds_.left, bounds_.top - parent_->bounds_.top};
}

/* Size */

void Panel::setSize(Length width, Length height) {
	setProperty(width_, width);
	setProperty(height_, height);
}

void Panel::setWidth(Length width) { setProperty(width_, width); }

void Panel::setHeight(Length height) { setProperty(height_, height); }

void Panel::setMinSize(Length minWidth, Length minHeight) {
	setProperty(minWidth_, minWidth);
	setProperty(minHeight_, minHeight);
}

void Panel::setMinWidth(Length minWidth) { setProperty(minWidth_, minWidth); }

void Panel::setMinHeight(Length minHeight) { setProperty(minHeight_, minHeight); }

void Panel::setMaxSize(std::optional<Length> maxWidth, std::optional<Length> maxHeight) {
	setProperty(maxWidth_, maxWidth);
	setProperty(maxHeight_, maxHeight);
}

void Panel::setMaxWidth(std::optional<Length> maxWidth) { setProperty(maxWidth_, maxWidth); }

void Panel::setMaxHeight(std::optional<Length> maxHeight) { setProperty(maxHeight_, maxHeight); }

void Panel::setAspectRatio(float ratio) {
	setProperty(aspectRatio_, std::isfinite(ratio) ? std::max(ratio, 0.0f) : 0.0f);
}

/* Anchors */

// Containers set their children's anchors on every pass: an anchor that stays the same changes nothing
void Panel::setAnchor(Edge edge, Length offset) {
	if(anchors_[index(edge)] == offset && (targetEdges_ & edgeBit(edge)) == 0) return;
	anchors_[index(edge)] = offset;
	targets_[index(edge)].reset();
	targetEdges_ &= static_cast<std::uint8_t>(~edgeBit(edge));
	invalidate();
}

void Panel::setAnchorTo(Edge edge, std::string id, Edge targetEdge, float offset) {
	AnchorTarget target{std::move(id), targetEdge, offset};
	if(anchors_[index(edge)] == px(0.0f) && targets_[index(edge)] == target) return;
	anchors_[index(edge)] = px(0.0f);
	targets_[index(edge)] = std::move(target);
	targetEdges_ |= edgeBit(edge);
	invalidate();
}

void Panel::clearAnchor(Edge edge) {
	if(!anchors_[index(edge)] && (targetEdges_ & edgeBit(edge)) == 0) return;
	anchors_[index(edge)].reset();
	targets_[index(edge)].reset();
	targetEdges_ &= static_cast<std::uint8_t>(~edgeBit(edge));
	invalidate();
}

std::optional<Length> Panel::anchor(Edge edge) const noexcept { return anchors_[index(edge)]; }

void Panel::setGrow(float grow) { setProperty(grow_, std::max(grow, 0.0f)); }

void Panel::setShrink(float shrink) { setProperty(shrink_, std::max(shrink, 0.0f)); }

void Panel::setBasis(std::optional<Length> basis) { setProperty(basis_, basis); }

void Panel::setAlignSelf(std::optional<CrossAlign> align) { setProperty(alignSelf_, align); }

void Panel::setJustifySelf(std::optional<CrossAlign> align) { setProperty(justifySelf_, align); }

void Panel::setGridCell(GridCell cell) { setProperty(gridCell_, cell); }

// Every panel below may move, so the whole window is laid out again
void Panel::setWritingDirection(WritingDirection direction) {
	if(direction == writingDirection_) return;
	writingDirection_ = direction;
	invalidate();
	if(window_) window_->invalidate();
}

Align Panel::readingAlign(Align align) const noexcept {
	if(!rightToLeft_ || align == Align::Center) return align;
	return align == Align::Start ? Align::End : Align::Start;
}

/* Scrolling */

void Panel::setScrollable(bool horizontal, bool vertical) {
	setProperty(scrollX_, horizontal);
	setProperty(scrollY_, vertical);
	if(!scrollX_) setProperty(scroll_.x, 0.0f);
	if(!scrollY_) setProperty(scroll_.y, 0.0f);
}

void Panel::scrollToStart() {
	if(scroll_ == Vec2{}) return;
	scroll_ = {};
	invalidate();
}

// Within the content laid out last time: the offset ranges over the part that doesn't fit
bool Panel::scrollBy(Vec2 delta) {
	const Vec2 before = scroll_;
	if(scrollX_)
		scroll_.x = std::clamp(scroll_.x + delta.x, std::min(contentMin_.x, 0.0f),
		                       std::max(contentMax_.x - size_.x, std::min(contentMin_.x, 0.0f)));
	if(scrollY_)
		scroll_.y = std::clamp(scroll_.y + delta.y, std::min(contentMin_.y, 0.0f),
		                       std::max(contentMax_.y - size_.y, std::min(contentMin_.y, 0.0f)));
	if(scroll_ == before) return false;
	invalidate();
	return true;
}

Vec2 Panel::scrollFor(const Rect& area) const noexcept {
	Vec2 delta;
	if(scrollY_) {
		if(area.bottom > frame_.bottom) delta.y = area.bottom - frame_.bottom;
		if(area.top - delta.y < frame_.top) delta.y = area.top - frame_.top;
	}
	if(scrollX_) {
		if(area.right > frame_.right) delta.x = area.right - frame_.right;
		if(area.left - delta.x < frame_.left) delta.x = area.left - frame_.left;
	}
	return delta;
}

void Panel::scrollIntoView() {
	for(Panel* ancestor = parent_; ancestor; ancestor = ancestor->parent_)
		if(ancestor->isScrollable()) ancestor->scrollBy(ancestor->scrollFor(frame_));
}

void Panel::reveal(std::optional<Rect> part) {
	const Rect area = part.value_or(frame_);
	const Rect from{area.left - frame_.left, area.top - frame_.top, area.right - frame_.left, area.bottom - frame_.top};
	for(Panel* ancestor = parent_; ancestor; ancestor = ancestor->parent_) {
		if(!ancestor->isScrollable()) continue;
		const Rect now{frame_.left + from.left, frame_.top + from.top, frame_.left + from.right,
		               frame_.top + from.bottom};
		if(ancestor->scrollBy(ancestor->scrollFor(now)) && window_) window_->updateLayout();
	}
}

/* Overlays */

void Panel::setOverlay(std::string anchorId, Placement placement, bool flip) {
	setProperty(overlay_, true);
	setProperty(overlayAnchor_, std::move(anchorId));
	setProperty(placement_, placement);
	setProperty(flip_, flip);
}

void Panel::clearOverlay() {
	setProperty(overlay_, false);
	setProperty(overlayAnchor_, std::string());
	setProperty(flip_, false);
	flipped_ = false;
}

/* Snapshots */

void Panel::setSnapshot(float scale, SnapshotHandler onImage) {
	const bool moved = !snapshot_; // out of the flow: the parent arranges its children again
	snapshot_ = std::make_unique<Snapshot>(Snapshot{scale > 0.0f && scale <= 4.0f ? scale : 1.0f, std::move(onImage)});
	if(moved) invalidate();
	else invalidatePaint(); // drawn again, at the new scale or to the new handler
}

void Panel::clearSnapshot() {
	if(!snapshot_) return;
	snapshot_.reset();
	invalidate();
}

void Panel::setTooltip(std::string text) { tooltip_ = std::move(text); }

void Panel::setAccessibleRole(std::string role) { role_ = std::move(role); }

void Panel::setAccessibleLabel(std::string label) { accessibleLabel_ = std::move(label); }

void Panel::setAccessibleDescription(std::string description) { description_ = std::move(description); }

/* Appearance */

void Panel::setColor(Color color) { setLook(color_, color); }

void Panel::setCornerRadii(CornerRadii radii) { setLook(radii_, radii); }

void Panel::setBorder(float width, Color color) {
	setLook(borderWidth_, width);
	setLook(borderColor_, color);
}

void Panel::setShadow(const Shadow& shadow) { setLook(shadow_, shadow); }

// A backdrop that changes nothing is none, so that backdrop() is nullptr exactly when nothing behind is read
void Panel::setBackdrop(std::optional<Backdrop> backdrop) {
	if(backdrop) backdrop = backdrop->clamped();
	if(backdrop && backdrop->isIdentity()) backdrop.reset();
	const bool same = backdrop_ ? backdrop == *backdrop_ : !backdrop;
	if(same) return;
	backdrop_ = backdrop ? std::make_unique<const Backdrop>(*backdrop) : nullptr;
	invalidatePaint();
}

// Momentum changes how the panel moves, never how it is drawn: nothing to repaint
void Panel::setMomentum(std::optional<Momentum> momentum) {
	momentum_ = momentum ? std::make_unique<const Momentum>(*momentum) : nullptr;
}

void Panel::setGradient(std::shared_ptr<const Gradient> gradient) {
	const bool same = gradient_ == gradient || (gradient_ && gradient && *gradient_ == *gradient);
	if(same) return;
	gradient_ = std::move(gradient);
	invalidatePaint();
}

void Panel::setCursor(Cursor cursor) {
	cursor_ = cursor;
	if(window_) window_->updateCursor();
}

void Panel::setVisible(bool visible) { setProperty(visible_, visible); }

void Panel::setTucked(bool tucked) {
	if(tucked_ == tucked) return;
	tucked_ = tucked;
	stowage_ = Stowage::InPlace; // a row, a column or a grid stows it as it lays out (Drawer::placeChildren())
	invalidate();
}

// A rotated panel's bounds are a bounding box: the parent already checked the point is inside its own bounds
Panel* Panel::hitTest(Vec2 point) noexcept {
	if(!shown_) return nullptr;
	if(isTransformed()) {
		const std::optional<Affine2> inverse = localTransform().inverse();
		if(!inverse) return nullptr; // flattened: never hit
		point = inverse->apply(point);
	}
	const bool inside = bounds_.contains(point);
	if(!inside && !(overflows() && childClip_.contains(point))) return nullptr;

	for(const auto& child : std::views::reverse(children_)) {
		if(child->isOverlay()) continue; // hit-tested by the window, above everything
		if(Panel* hit = child->hitTest(point)) return hit;
	}

	return inside && !hitThrough_ ? this : nullptr;
}

Rect Panel::clipInSpace(const Rect& clip) const noexcept {
	const std::optional<Affine2> inverse = localTransform().inverse();
	return inverse ? inverse->boundingBox(clip) : frame_; // flattened: it draws nothing anyway
}

void Panel::setTransform(const Affine2& transform, Vec2 origin) {
	setProperty(transform_, transform);
	setProperty(transformOrigin_, origin);
}

void Panel::setParentTransform(const Affine2& transform) { setProperty(parentTransform_, transform); }

Affine2 Panel::localTransform() const noexcept {
	if(transform_.isIdentity()) return parentTransform_;
	const Affine2 own =
	    transform_.about({frame_.left + transformOrigin_.x * size_.x, frame_.top + transformOrigin_.y * size_.y});
	return parentTransform_.isIdentity() ? own : parentTransform_ * own;
}

Affine2 Panel::worldTransform() const noexcept {
	Affine2 world = localTransform();
	for(const Panel* panel = this; !panel->isOverlay() && panel->parent_;) {
		panel = panel->parent_;
		if(panel->isTransformed()) world = panel->localTransform() * world;
	}
	return world;
}

std::optional<Vec2> Panel::toLocal(Vec2 point) const noexcept {
	const Affine2 world = worldTransform();
	if(world.isIdentity()) return point;
	const std::optional<Affine2> inverse = world.inverse();
	return inverse ? std::optional<Vec2>{inverse->apply(point)} : std::nullopt;
}

Rect Panel::screenBounds() const noexcept {
	const Affine2 world = worldTransform();
	return world.isIdentity() ? bounds_ : world.boundingBox(bounds_);
}

// Square corners keep the plain fill, so panels without the new properties look exactly as they always have. A
// morph's look reaches only the renderer's recorder (lookOf() is empty for any other painter, and for pictures), and
// only for a panel presented: the others pay no cast
void Panel::paint(Painter& painter) const {
	static const detail::PaintLook unchanged{};
	const detail::PaintLook& look =
	    presentation_ && !presentation_->idle() ? detail::PaintRecorder::lookOf(painter) : unchanged;
	const Rect frame = look.box.value_or(frame_);
	const CornerRadii radii = look.radius ? CornerRadii::all(*look.radius) : radii_;
	const Color color = look.background.value_or(color_);
	const float borderWidth = look.borderWidth.value_or(borderWidth_);
	if(shadow_.isVisible()) painter.drawShadow(frame, radii, shadow_);
	if(backdrop_) painter.drawBackdrop(frame, radii, color, *backdrop_); // its colour over what is behind
	else if(radii.isSquare()) painter.fillRect(look.box ? frame : bounds_, color);
	else painter.fillRoundedRect(frame, radii, color);
	if(gradient_) painter.fillGradient(frame, radii, *gradient_);
	if(borderWidth > 0.0f) painter.strokeRoundedRect(frame, radii, borderWidth, look.border.value_or(borderColor_));
}

void Panel::paintOver(Painter& painter) const {
	paintScrollBar(painter, ScrollBar::Axis::Vertical);
	paintScrollBar(painter, ScrollBar::Axis::Horizontal);
}

void Panel::paintScrollBar(Painter& painter, ScrollBar::Axis axis) const {
	if(window_ && !window_->showsScrollBars(*this)) return;
	const std::optional<ScrollBar> bar = scrollBar(axis);
	if(bar) bar->paint(painter, window_ && window_->isScrollBarActive(*this, axis));
}

// As long as the content laid out last time, which may start before the panel does (scrollBy())
std::optional<ScrollBar> Panel::scrollBar(ScrollBar::Axis axis) const {
	const bool vertical = axis == ScrollBar::Axis::Vertical;
	if(!(vertical ? scrollY_ : scrollX_)) return std::nullopt;
	const float first = std::min(vertical ? contentMin_.y : contentMin_.x, 0.0f);
	return ScrollBar{.area = frame_,
	                 .content = (vertical ? contentMax_.y : contentMax_.x) - first,
	                 .offset = (vertical ? scroll_.y : scroll_.x) - first,
	                 .axis = axis,
	                 .color = colors::muted.withAlpha(0.7f)};
}

void Panel::scrollBarTo(ScrollBar::Axis axis, float offset) {
	const std::optional<ScrollBar> bar = scrollBar(axis);
	if(!bar) return;
	const float delta = std::clamp(offset, 0.0f, bar->reach()) - bar->offset;
	scrollContent(axis == ScrollBar::Axis::Vertical ? Vec2{0.0f, delta} : Vec2{delta, 0.0f});
}

bool Panel::pressCancelled() const noexcept { return window_ && window_->cancellingPress(); }

bool Panel::hasFocus() const noexcept { return window_ && window_->focusedPanel() == this; }

} // namespace affresco
