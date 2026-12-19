/// @file
/// Window::sculpt(): the person moves and tucks the window's parts by hand, in a mode the window owns, while the
/// screen hears no input. The halo, the drag and its drop line, the eraser and the keyboard's gestures; what they draw
/// is detail::SculptLayer (SculptLayer.cpp).

#include "Sculpting.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace affresco {

namespace {

constexpr float dragDistance = 4.0f;  ///< How far a press moves before it is a drag, in window units.
constexpr float gripLength = 18.0f;   ///< The grip's length, across the axis it moves along.
constexpr float gripThickness = 6.0f; ///< The grip's thickness.
constexpr float lineThickness = 2.0f; ///< The drop line's thickness.

/// The centre of a rectangle.
/// @param rect The rectangle.
/// @return Its centre.
Vec2 centreOf(const Rect& rect) { return {(rect.left + rect.right) / 2.0f, (rect.top + rect.bottom) / 2.0f}; }

/// Collects the parts right below a panel: in its subtree, not inside another part, shown, in tree order.
/// @param part Which panels are parts.
/// @param top The panel.
/// @param out Gets them.
void partsBelow(const std::function<Panel*(Panel*)>& part, const Panel& top, std::vector<Panel*>& out) {
	for(const auto& child : top.children()) {
		if(!child->isShown()) continue;
		if(part(child.get()) == child.get()) out.push_back(child.get());
		else partsBelow(part, *child, out);
	}
}

/// Collects every part in a subtree, shown, in tree order (Tab's order).
/// @param part Which panels are parts.
/// @param panel The subtree.
/// @param out Gets them.
void allParts(const std::function<Panel*(Panel*)>& part, Panel& panel, std::vector<Panel*>& out) {
	if(!panel.isShown()) return;
	if(part(&panel) == &panel) out.push_back(&panel);
	for(const auto& child : panel.children()) allParts(part, *child, out);
}

/// Whether a rectangle comes before a point in the order of parts laid out along an axis that may wrap: on an
/// earlier line, or on the point's line and before it.
/// @param rect The part's rectangle.
/// @param point The point.
/// @param horizontal Whether the parts run along x (lines are rows) or y (lines are columns).
/// @return true if it does.
bool comesBefore(const Rect& rect, Vec2 point, bool horizontal) {
	const Vec2 centre = centreOf(rect);
	if(horizontal) return rect.bottom < point.y || (rect.top <= point.y && centre.x < point.x);
	return rect.right < point.x || (rect.left <= point.x && centre.y < point.y);
}

/// Where the drop line goes for a place among parts: between the one before and the one after, across the axis.
/// @param others The parts' rectangles, in order.
/// @param place The place: an index of @p others, or its size for after the last.
/// @param horizontal Whether they run along x.
/// @return The line.
Rect dropLineAt(const std::vector<Rect>& others, std::size_t place, bool horizontal) {
	const Rect& next = others[std::min(place, others.size() - 1U)];
	const bool after = place >= others.size();
	float along =
	    horizontal ? (after ? next.right + 1.0f : next.left - 1.0f) : (after ? next.bottom + 1.0f : next.top - 1.0f);
	if(!after && place > 0U) { // centred in the gap between the two, when they are on one line
		const Rect& previous = others[place - 1U];
		const float end = horizontal ? previous.right : previous.bottom;
		const float start = horizontal ? next.left : next.top;
		if(end <= start) along = (end + start) / 2.0f;
	}
	const float half = lineThickness / 2.0f;
	if(horizontal) return {along - half, next.top, along + half, next.bottom};
	return {next.left, along - half, next.right, along + half};
}

/// The grip of a part: a short bar across the middle of its leading edge, along the axis it moves on.
/// @param part The part's rectangle.
/// @param horizontal Whether it moves along x.
/// @return The grip.
Rect gripOf(const Rect& part, bool horizontal) {
	const Vec2 centre = centreOf(part);
	const float half = gripThickness / 2.0f, length = gripLength / 2.0f;
	if(horizontal) return {part.left - half, centre.y - length, part.left + half, centre.y + length};
	return {centre.x - length, part.top - half, centre.x + length, part.top + half};
}

/// Whether a panel is one of a list, or inside one of them.
/// @param panel The panel.
/// @param list The list.
/// @return true if so.
bool inside(const Panel* panel, const std::vector<Panel*>& list) {
	for(const Panel* above = panel; above; above = above->parent())
		if(std::ranges::find(list, above) != list.end()) return true;
	return false;
}

} // namespace

/* The mode's state */

void Window::Sculpting::cancel() {
	pressed = nullptr;
	dragging = erasing = false;
	drop.reset();
	painted.clear();
}

std::vector<Panel*> Window::Sculpting::tucked(Panel& root, std::vector<Panel*> stroke) const {
	std::erase_if(stroke, [&](const Panel* one) { // the top part, with no part above it, stays
		for(Panel* above = one->parent(); above; above = above->parent())
			if(partOf(above) == above) return false;
		return true;
	});
	std::vector<Panel*> all;
	allParts(options.part, root, all);
	std::vector<Panel*> parts;
	for(Panel* one : all)
		if(std::ranges::find(stroke, one) != stroke.end() && !inside(one->parent(), stroke)) parts.push_back(one);
	return parts;
}

Panel* Window::Sculpting::cycled(Panel& root, bool forward) const {
	std::vector<Panel*> all;
	allParts(options.part, root, all);
	if(all.empty()) return nullptr;
	const auto found = std::ranges::find(all, part);
	if(found == all.end()) return forward ? all.front() : all.back();
	const auto at = static_cast<std::size_t>(std::distance(all.begin(), found));
	return all[forward ? (at + 1U) % all.size() : (at + all.size() - 1U) % all.size()];
}

std::optional<std::size_t> Window::Sculpting::stepped(Key key, Mods mods) const {
	const bool earlier = key == Key::Left || key == Key::Up, later = key == Key::Right || key == Key::Down;
	const std::optional<std::size_t> at = index();
	if(!mods.alt() || (!earlier && !later) || !at) return std::nullopt;
	if((earlier && *at == 0U) || (later && *at >= others().size())) return std::nullopt; // at that end already
	return earlier ? *at - 1U : *at + 1U;
}

SculptGesture Window::Sculpting::movedTo(std::size_t place) const {
	const std::vector<Panel*> rest = others();
	return {SculptAction::Move,
	        {part},
	        place < rest.size() ? rest[place] : nullptr,
	        place > 0U ? rest[place - 1U] : nullptr,
	        place};
}

Panel* Window::Sculpting::partOf(Panel* panel) const {
	if(!panel || !options.part) return nullptr;
	Panel* found = options.part(panel);
	return found && found->isShown() ? found : nullptr;
}

bool Window::Sculpting::setPart(Panel* panel) {
	if(panel == part) return false;
	part = panel;
	parent = nullptr;
	siblings.clear();
	if(!panel) return true;
	for(Panel* above = panel->parent(); above && !parent; above = above->parent())
		if(partOf(above) == above) parent = above;
	if(!parent) return true;
	partsBelow(options.part, *parent, siblings);
	if(std::ranges::find(siblings, panel) == siblings.end()) siblings.clear(); // not right below it: no place to move
	float lowX = 0.0f, highX = 0.0f, lowY = 0.0f, highY = 0.0f;
	for(std::size_t index = 0; index < siblings.size(); ++index) {
		const Vec2 centre = centreOf(siblings[index]->screenBounds());
		lowX = index == 0U ? centre.x : std::min(lowX, centre.x);
		highX = index == 0U ? centre.x : std::max(highX, centre.x);
		lowY = index == 0U ? centre.y : std::min(lowY, centre.y);
		highY = index == 0U ? centre.y : std::max(highY, centre.y);
	}
	horizontal = highX - lowX > highY - lowY; // the way their centres spread
	return true;
}

std::vector<Panel*> Window::Sculpting::others() const {
	std::vector<Panel*> list;
	list.reserve(siblings.size());
	for(Panel* sibling : siblings)
		if(sibling != part) list.push_back(sibling);
	return list;
}

std::optional<std::size_t> Window::Sculpting::index() const {
	const auto found = std::ranges::find(siblings, part);
	if(found == siblings.end()) return std::nullopt;
	return static_cast<std::size_t>(std::distance(siblings.begin(), found));
}

detail::SculptLook Window::Sculpting::look() const {
	detail::SculptLook drawn;
	if(erasing) {
		drawn.painted.reserve(painted.size());
		for(const Panel* one : painted) drawn.painted.push_back(one->screenBounds());
		return drawn;
	}
	if(!part) return drawn;
	drawn.halo = part->screenBounds();
	if(siblings.size() > 1U) drawn.grip = gripOf(*drawn.halo, horizontal);
	drawn.siblings.reserve(siblings.size());
	for(const Panel* sibling : siblings)
		if(sibling != part) drawn.siblings.push_back(sibling->screenBounds());
	if(dragging && drop && !drawn.siblings.empty()) drawn.dropLine = dropLineAt(drawn.siblings, *drop, horizontal);
	return drawn;
}

/* The mode */

std::uint64_t Window::sculpt(SculptOptions options, std::function<void(const SculptGesture&)> gestured) {
	if(sculpting_) return 0;
	auto sculpting = std::make_unique<Sculpting>();
	sculpting->id = nextSculpt_++;
	sculpting->gestured = std::move(gestured);
	sculpting->layer = std::make_unique<detail::SculptLayer>(options.color);
	sculpting->layer->attachTo(this);
	sculpting->options = std::move(options);
	sculpting_ = std::move(sculpting);
	updateLayout(); // what is shown now, for where the halo starts
	sculpting_->setPart(sculpting_->partOf(focused_ ? focused_ : hovered_));
	grabbed_ = nullptr; // a drag under way ends: its release goes to sculpting
	requestLayout();
	return sculpting_->id;
}

void Window::endSculpt(std::uint64_t id) {
	if(!sculpting_ || sculpting_->id != id) return;
	cancelTimer(sculpting_->noteTimer);
	sculpting_.reset();
	requestLayout();
}

Panel* Window::sculptedPart() const noexcept { return sculpting_ ? sculpting_->part : nullptr; }

const Panel* Window::sculptLayer() const noexcept { return sculpting_ ? sculpting_->layer.get() : nullptr; }

void Window::noteSculpt(std::string text) {
	if(!sculpting_) return;
	Sculpting& sculpting = *sculpting_;
	cancelTimer(std::exchange(sculpting.noteTimer, 0));
	sculpting.note = std::move(text);
	if(!sculpting.note.empty())
		sculpting.noteTimer = setTimer(sculptNoteMs, [this, id = sculpting.id] {
			if(!sculpting_ || sculpting_->id != id) return;
			sculpting_->noteTimer = 0;
			sculpting_->note.clear();
			requestLayout();
		});
	requestLayout();
}

void Window::layoutSculpt() {
	if(!sculpting_ || !pickLayerVisible_) return;
	const auto width = static_cast<float>(width_), height = static_cast<float>(height_);
	sculpting_->layer->place(sculpting_->look(), sculpting_->note, Vec2{width, height});
	const Rect area{0.0f, 0.0f, width, height};
	sculpting_->layer->layout(area, area, Vec2{width, height}, true);
	drawn_.push_back(sculpting_->layer.get());
}

void Window::sculptMove(Vec2 position) {
	Sculpting& sculpting = *sculpting_;
	Panel* const over = sculpting.partOf(panelAt(position));
	if(sculpting.erasing) {
		if(over && std::ranges::find(sculpting.painted, over) == sculpting.painted.end()) {
			sculpting.painted.push_back(over);
			requestLayout();
		}
		return;
	}
	if(!sculpting.pressed) {
		if(sculpting.setPart(over)) requestLayout();
		return;
	}
	const Vec2 travel{position.x - sculpting.pressedAt.x, position.y - sculpting.pressedAt.y};
	if(!sculpting.dragging && std::hypot(travel.x, travel.y) < dragDistance) return;
	if(sculpting.siblings.size() < 2U) return; // nothing to move among
	sculpting.dragging = true;
	std::size_t place = 0;
	for(const Panel* other : sculpting.others())
		if(comesBefore(other->screenBounds(), position, sculpting.horizontal)) ++place;
	if(sculpting.drop != place) {
		sculpting.drop = place;
		requestLayout();
	}
}

// A left press on a part starts a drag of it (with Shift, a stroke of the eraser); its release ends it: so the whole
// click is sculpting's, and no release of it reaches the screen after the mode
void Window::sculptButton(const MouseButtonEvent& event) {
	if(event.button != MouseButton::Left) return;
	Sculpting& sculpting = *sculpting_;
	if(event.action == Action::Press) {
		Panel* const over = sculpting.partOf(panelAt(event.position));
		if(event.mods.shift()) {
			sculpting.erasing = true;
			sculpting.painted.clear();
			if(over) sculpting.painted.push_back(over);
		} else {
			sculpting.setPart(over);
			sculpting.pressed = over;
			sculpting.pressedAt = event.position;
		}
		requestLayout();
		return;
	}
	if(event.action != Action::Release) return;
	requestLayout();
	if(std::exchange(sculpting.erasing, false)) {
		SculptGesture gesture{.action = SculptAction::Tuck};
		gesture.parts = sculpting.tucked(root_, std::exchange(sculpting.painted, {}));
		if(!gesture.parts.empty()) sculptGesture(std::move(gesture));
		return;
	}
	const bool dragged = std::exchange(sculpting.dragging, false);
	const std::optional<std::size_t> drop = std::exchange(sculpting.drop, std::nullopt);
	const Panel* const moved = std::exchange(sculpting.pressed, nullptr);
	if(!moved || moved != sculpting.part) return;
	if(!dragged && moved->isGhosted()) { // a click on a tucked part, ghosted in its parent's drawer, brings it back
		sculptGesture({SculptAction::Untuck, {sculpting.part}, nullptr, nullptr, 0});
		return;
	}
	if(dragged && drop && sculpting.index() != drop) sculptGesture(sculpting.movedTo(*drop)); // not where it was
}

void Window::sculptKey(const KeyEvent& event) {
	if(event.action != Action::Press) return;
	Sculpting& sculpting = *sculpting_;
	const Key key = event.key;
	if(key == Key::Escape) {
		sculpting.cancel();
		requestLayout();
	} else if(key == Key::Tab) {
		if(sculpting.setPart(sculpting.cycled(root_, !event.mods.shift()))) requestLayout();
	} else if(!sculpting.part || !sculpting.parent) { // the top part is neither moved nor tucked
		return;
	} else if(key == Key::Delete || key == Key::Backspace) {
		const SculptAction action = sculpting.part->isGhosted() ? SculptAction::Untuck : SculptAction::Tuck;
		sculptGesture({action, {sculpting.part}, nullptr, nullptr, 0});
	} else if(const std::optional<std::size_t> place = sculpting.stepped(key, event.mods)) {
		sculptGesture(sculpting.movedTo(*place));
	}
}

void Window::sculptGesture(SculptGesture gesture) {
	if(!routingOwnPress() || !sculpting_->gestured) return;
	// The callback runs once the event is delivered; the parts may go before (forgetInSculpt())
	sculpting_->pending.push_back(std::move(gesture));
	defer([this, id = sculpting_->id] {
		if(!sculpting_ || sculpting_->id != id || sculpting_->pending.empty()) return; // ended since (endSculpt())
		const SculptGesture next = std::move(sculpting_->pending.front());
		sculpting_->pending.erase(sculpting_->pending.begin());
		if(next.parts.empty()) return;                                                   // every part it was about went
		const std::function<void(const SculptGesture&)> gestured = sculpting_->gestured; // it may end the mode
		gestured(next);
	});
}

void Window::forgetInSculpt(const Panel& panel) noexcept {
	Sculpting& sculpting = *sculpting_;
	if(sculpting.part == &panel || sculpting.parent == &panel ||
	   std::ranges::find(sculpting.siblings, &panel) != sculpting.siblings.end()) {
		sculpting.part = sculpting.parent = nullptr; // the next move finds one
		sculpting.siblings.clear();
		sculpting.dragging = false;
		sculpting.drop.reset();
		requestLayout();
	}
	if(sculpting.pressed == &panel) sculpting.pressed = nullptr;
	std::erase(sculpting.painted, &panel);
	for(SculptGesture& gesture : sculpting.pending) {
		std::erase(gesture.parts, &panel);
		if(gesture.before == &panel) gesture.before = nullptr;
		if(gesture.after == &panel) gesture.after = nullptr;
	}
}

} // namespace affresco
