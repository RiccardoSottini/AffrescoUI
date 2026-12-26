/// @file
/// Window::sculpt(): the person moves, places, resizes, tucks, removes and cuts out the window's parts by hand, in a
/// mode the window owns, while the screen hears no input. The halo and its bar, the drag and where it drops, the
/// placement and its snapping, the resize handles, the eraser and the keyboard's gestures; what they draw is
/// detail::SculptLayer (SculptLayer.cpp).

#include "Sculpting.hpp"
#include "Toolboxing.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace affresco {

namespace {

constexpr float dragDistance = 4.0f;  ///< How far a press moves before it is a drag, in window units.
constexpr float gripLength = 18.0f;   ///< The grip's length, across the axis it moves along.
constexpr float gripThickness = 6.0f; ///< The grip's thickness.
constexpr float lineThickness = 2.0f; ///< The drop line's thickness.
constexpr float snapDistance = 6.0f;  ///< How near an edge or a centre a placement snaps to it, in window units.
constexpr float handleSize = 8.0f;    ///< A resize handle's side.
constexpr float smallest = 8.0f;      ///< The smallest a resize makes a part.

constexpr unsigned edgeLeft = 1U;   ///< A resize drags the left edge.
constexpr unsigned edgeRight = 2U;  ///< A resize drags the right edge.
constexpr unsigned edgeTop = 4U;    ///< A resize drags the top edge.
constexpr unsigned edgeBottom = 8U; ///< A resize drags the bottom edge.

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

/// A panel's whole box in the window, as its parent lays it out: not cut to what a scrolled or clipping parent
/// shows of it, as screenBounds() is.
/// @param panel The panel.
/// @return The box, in window units.
Rect wholeBox(const Panel& panel) {
	const Affine2 world = panel.worldTransform();
	return world.isIdentity() ? panel.frame() : world.boundingBox(panel.frame());
}

/// The room a panel lays its children out in, in the window: its box inside its content inset, moved by its scroll,
/// where an offset of 0 and a percentage of 100 are.
/// @param holder The panel.
/// @return The room, in window units.
Rect roomOf(const Panel& holder) {
	const Rect frame = holder.frame();
	const Rect& inset = holder.contentInset();
	const Vec2 scroll = holder.scrollOffset();
	const Vec2 inner = holder.contentSize();
	const Vec2 origin = holder.worldTransform().apply({frame.left + inset.left - scroll.x, frame.top + inset.top - scroll.y});
	return {origin.x, origin.y, origin.x + inner.x, origin.y + inner.y};
}

/// Moves a rectangle.
/// @param rect The rectangle.
/// @param by How far.
/// @return It moved.
Rect shifted(const Rect& rect, Vec2 by) {
	return {rect.left + by.x, rect.top + by.y, rect.right + by.x, rect.bottom + by.y};
}

/// The nearest of some lines to any of a box's three lines on an axis (its two edges and its centre), within
/// snapDistance.
/// @param low The box's near edge.
/// @param high Its far edge.
/// @param lines The lines it may snap to.
/// @return How far to move the box, and the line it meets; std::nullopt when none is near.
std::optional<std::pair<float, float>> snapOf(float low, float high, const std::vector<float>& lines) {
	std::optional<std::pair<float, float>> best;
	for(const float own : {low, (low + high) / 2.0f, high})
		for(const float line : lines)
			if(std::abs(line - own) <= snapDistance && (!best || std::abs(line - own) < std::abs(best->first)))
				best = std::pair{line - own, line};
	return best;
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

Rect detail::dropLineAt(const std::vector<Rect>& others, std::size_t place, bool horizontal) {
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

/* The mode's state */

void Window::Sculpting::cancel() {
	pressed = nullptr;
	dragging = erasing = outside = false;
	drop.reset();
	painted.clear();
	preview.reset();
	guides.clear();
	grab = Grab::Move;
	edges = 0;
	setInto(nullptr);
	holds.clear();
}

std::vector<Panel*> Window::Sculpting::tucked(Panel& root, std::vector<Panel*> stroke) const {
	std::erase_if(stroke, [&](const Panel* one) { return partAbove(*one) == nullptr; }); // the top part stays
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
	const std::vector<Panel*> rest = among();
	place = std::min(place, rest.size());
	SculptGesture gesture{SculptAction::Move,
	                      {part},
	                      place < rest.size() ? rest[place] : nullptr,
	                      place > 0U ? rest[place - 1U] : nullptr,
	                      place};
	gesture.into = into;
	return gesture;
}

std::string Window::Sculpting::kindWord() const {
	if(!kind.empty()) return kind;
	return horizontal ? "row" : "column";
}

Panel* Window::Sculpting::partOf(Panel* panel) const {
	if(!panel || !options.part) return nullptr;
	Panel* found = options.part(panel);
	return found && found->isShown() ? found : nullptr;
}

Panel* Window::Sculpting::partAbove(const Panel& panel) const {
	for(Panel* above = panel.parent(); above; above = above->parent())
		if(partOf(above) == above) return above;
	return nullptr;
}

SculptTraits Window::Sculpting::traitsOf(Panel& panel) const {
	return options.traits ? options.traits(panel) : SculptTraits{};
}

bool Window::Sculpting::setPart(Panel* panel) {
	if(panel == part) return false;
	part = panel;
	parent = nullptr;
	siblings.clear();
	traits = {};
	kind.clear();
	if(!panel) return true;
	traits = traitsOf(*panel);
	parent = partAbove(*panel);
	if(!parent) return true;
	kind = traitsOf(*parent).kind;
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
	horizontal = siblings.size() > 1U ? highX - lowX > highY - lowY : kind == "row"; // the way their centres spread
	return true;
}

void Window::Sculpting::refresh(std::uint64_t generation) {
	if(siblingsOf == generation || pressed || erasing) return;
	siblingsOf = generation;
	if(Panel* const kept = std::exchange(part, nullptr)) static_cast<void>(setPart(kept));
}

bool Window::Sculpting::onHalo(Vec2 at) const {
	if(!part || !parent) return false;
	if(layer->bar().isShown() && layer->bar().screenBounds().contains(at)) return true;
	if(layer->grip().isShown() && layer->grip().screenBounds().contains(at)) return true;
	return std::ranges::any_of(handles(), [&](const std::pair<Rect, unsigned>& handle) {
		return handle.first.contains(at);
	});
}

std::vector<Panel*> Window::Sculpting::others() const {
	std::vector<Panel*> list;
	list.reserve(siblings.size());
	for(Panel* sibling : siblings)
		if(sibling != part) list.push_back(sibling);
	return list;
}

std::vector<Panel*> Window::Sculpting::among() const { return into ? intoParts : others(); }

bool Window::Sculpting::holdsParts(Panel& panel) {
	for(const auto& [known, holding] : holds)
		if(known == &panel) return holding;
	const bool holding = traitsOf(panel).holds;
	holds.emplace_back(&panel, holding);
	return holding;
}

Panel* Window::Sculpting::containerAt(Panel* hit) {
	for(Panel* over = partOf(hit); over; over = partAbove(*over)) {
		if(over == parent) return parent;
		if(inside(over, {part})) continue; // never into itself
		if(holdsParts(*over)) return over;
	}
	return parent;
}

void Window::Sculpting::setInto(Panel* container) {
	into = container == parent ? nullptr : container;
	intoParts.clear();
	if(!into) return;
	partsBelow(options.part, *into, intoParts);
	std::erase(intoParts, part);
	if(intoParts.size() < 2U) {
		intoHorizontal = holdsParts(*into) && traitsOf(*into).kind == "row";
		return;
	}
	const Vec2 first = centreOf(intoParts.front()->screenBounds()), last = centreOf(intoParts.back()->screenBounds());
	intoHorizontal = std::abs(last.x - first.x) > std::abs(last.y - first.y);
}

std::pair<Rect, Vec2> Window::Sculpting::relative(const Rect& box) const {
	const Panel* holder = part ? part->parent() : nullptr;
	if(!holder) return {box, Vec2{}};
	const Rect room = roomOf(*holder);
	return {shifted(box, Vec2{-room.left, -room.top}), Vec2{room.right - room.left, room.bottom - room.top}};
}

void Window::Sculpting::place(Vec2 travel) {
	Rect box = shifted(from, travel);
	guides.clear();
	const Panel* holder = part->parent();
	if(!shift && holder) {
		const Rect room = roomOf(*holder);
		std::vector<float> xs{room.left, (room.left + room.right) / 2.0f, room.right};
		std::vector<float> ys{room.top, (room.top + room.bottom) / 2.0f, room.bottom};
		for(const Panel* other : others()) {
			const Rect edge = other->screenBounds();
			xs.insert(xs.end(), {edge.left, edge.right});
			ys.insert(ys.end(), {edge.top, edge.bottom});
		}
		if(const auto x = snapOf(box.left, box.right, xs)) {
			box = shifted(box, Vec2{x->first, 0.0f});
			guides.push_back({x->second - 0.5f, room.top, x->second + 0.5f, room.bottom});
		}
		if(const auto y = snapOf(box.top, box.bottom, ys)) {
			box = shifted(box, Vec2{0.0f, y->first});
			guides.push_back({room.left, y->second - 0.5f, room.right, y->second + 0.5f});
		}
	}
	preview = Rect{std::round(box.left), std::round(box.top), std::round(box.right), std::round(box.bottom)};
}

void Window::Sculpting::resize(Vec2 travel) {
	Rect box = from;
	if((edges & edgeLeft) != 0U) box.left = std::min(from.left + travel.x, from.right - smallest);
	if((edges & edgeRight) != 0U) box.right = std::max(from.right + travel.x, from.left + smallest);
	if((edges & edgeTop) != 0U) box.top = std::min(from.top + travel.y, from.bottom - smallest);
	if((edges & edgeBottom) != 0U) box.bottom = std::max(from.bottom + travel.y, from.top + smallest);
	const float width = from.right - from.left, height = from.bottom - from.top;
	const bool corner = (edges & (edgeLeft | edgeRight)) != 0U && (edges & (edgeTop | edgeBottom)) != 0U;
	if(shift && corner && width > 0.0f && height > 0.0f) { // the ratio kept: the larger change leads
		const float wide = (box.right - box.left) / width, tall = (box.bottom - box.top) / height;
		const float scale = std::max(wide, tall);
		const float newWidth = width * scale, newHeight = height * scale;
		if((edges & edgeLeft) != 0U) box.left = box.right - newWidth;
		else box.right = box.left + newWidth;
		if((edges & edgeTop) != 0U) box.top = box.bottom - newHeight;
		else box.bottom = box.top + newHeight;
	}
	preview = Rect{std::round(box.left), std::round(box.top), std::round(box.right), std::round(box.bottom)};
}

std::vector<std::pair<Rect, unsigned>> Window::Sculpting::handles() const {
	std::vector<std::pair<Rect, unsigned>> list;
	if(!part || !parent || (!traits.width && !traits.height)) return list;
	const Rect box = preview.value_or(part->screenBounds());
	const Vec2 centre = centreOf(box);
	const float half = handleSize / 2.0f;
	const auto at = [&](float x, float y, unsigned dragged) {
		list.emplace_back(Rect{x - half, y - half, x + half, y + half}, dragged);
	};
	if(traits.width) {
		at(box.left, centre.y, edgeLeft);
		at(box.right, centre.y, edgeRight);
	}
	if(traits.height) {
		at(centre.x, box.top, edgeTop);
		at(centre.x, box.bottom, edgeBottom);
	}
	if(traits.width && traits.height) {
		at(box.left, box.top, edgeLeft | edgeTop);
		at(box.right, box.top, edgeRight | edgeTop);
		at(box.left, box.bottom, edgeLeft | edgeBottom);
		at(box.right, box.bottom, edgeRight | edgeBottom);
	}
	return list;
}

Panel* Window::Sculpting::hop(Panel& root, bool forward) {
	if(!part || !parent) return nullptr;
	std::vector<Panel*> all;
	allParts(options.part, root, all);
	const auto found = std::ranges::find(all, parent);
	if(found == all.end()) return nullptr;
	const auto at = static_cast<std::size_t>(std::distance(all.begin(), found));
	const std::string own = traitsOf(*parent).kind;
	const auto fits = [&](Panel* other) {
		if(other == parent || inside(other, {part}) || inside(parent, {other})) return false; // itself, or above
		if(!holdsParts(*other)) return false;
		return traitsOf(*other).kind == own;
	};
	if(forward) {
		for(std::size_t index = at + 1U; index < all.size(); ++index)
			if(fits(all[index])) return all[index];
	} else {
		for(std::size_t index = at; index-- > 0U;)
			if(fits(all[index])) return all[index];
	}
	return nullptr;
}

std::optional<std::size_t> Window::Sculpting::index() const {
	const auto found = std::ranges::find(siblings, part);
	if(found == siblings.end()) return std::nullopt;
	return static_cast<std::size_t>(std::distance(siblings.begin(), found));
}

detail::SculptLook Window::Sculpting::stroke() const {
	detail::SculptLook drawn;
	drawn.painted.reserve(painted.size());
	for(const Panel* one : painted) drawn.painted.push_back(one->screenBounds());
	return drawn;
}

void Window::Sculpting::lookAmong(detail::SculptLook& drawn) const {
	const bool moving = dragging && grab == Grab::Move;
	const std::vector<Panel*> outlined = moving ? among() : others();
	drawn.siblings.reserve(outlined.size());
	for(const Panel* sibling : outlined) drawn.siblings.push_back(sibling->screenBounds());
	if(!moving || outside) return;
	if(into && intoParts.empty()) drawn.target = into->screenBounds(); // an empty part lights up
	else if(drop && !drawn.siblings.empty())
		drawn.dropLine = detail::dropLineAt(drawn.siblings, *drop, into ? intoHorizontal : horizontal);
}

detail::SculptLook Window::Sculpting::look() const {
	if(erasing) return stroke();
	detail::SculptLook drawn;
	if(!part) return drawn;
	drawn.halo = preview.value_or(part->screenBounds());
	const bool handled = horizontal ? traits.width : traits.height; // a handle sits on that edge's middle
	if(parent && grab == Grab::Move && (dragging || !handled)) drawn.grip = gripOf(*drawn.halo, horizontal);
	lookAmong(drawn);
	if(!dragging || grab == Grab::Resize)
		for(const auto& handle : handles()) {
			drawn.handles.push_back(handle.first);
			drawn.handleEdges.push_back(handle.second);
		}
	drawn.guides = guides;
	if(parent && !dragging)
		drawn.bar = detail::SculptBar{.over = *drawn.halo,
		                              .name = traits.name.empty() ? "this part" : traits.name,
		                              .tucked = part->isGhosted(),
		                              .cuttable = traits.cuttable};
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

Panel* Window::sculptLayer() noexcept { return sculpting_ ? sculpting_->layer.get() : nullptr; }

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
	sculpting.lastAt = position;
	Panel* const over = sculpting.partOf(panelAt(position));
	if(sculpting.erasing) {
		if(over && std::ranges::find(sculpting.painted, over) == sculpting.painted.end()) {
			sculpting.painted.push_back(over);
			requestLayout();
		}
		return;
	}
	if(!sculpting.pressed) {
		if(overOverlays(position)) return; // the Toolbox and the frame are the window's, not parts: the halo stays
		sculpting.refresh(treeGeneration_);
		if(sculpting.onHalo(position)) return; // its bar and handles stand out of its part: the press lands on them
		if(sculpting.setPart(over)) requestLayout();
		return;
	}
	const Vec2 travel{position.x - sculpting.pressedAt.x, position.y - sculpting.pressedAt.y};
	if(!sculpting.dragging && std::hypot(travel.x, travel.y) < dragDistance) return;
	if(!sculpting.parent) return; // the top part stays (its release says so)
	sculpting.dragging = true;
	requestLayout();
	sculptDrag(position, travel);
}

void Window::sculptDrag(Vec2 position, Vec2 travel) {
	Sculpting& sculpting = *sculpting_;
	if(sculpting.grab == Sculpting::Grab::Place) {
		sculpting.place(travel);
		return;
	}
	if(sculpting.grab == Sculpting::Grab::Resize) {
		sculpting.resize(travel);
		return;
	}
	const auto width = static_cast<float>(width_), height = static_cast<float>(height_);
	sculpting.outside = position.x < 0.0f || position.y < 0.0f || position.x >= width || position.y >= height;
	if(sculpting.outside) return;
	Panel* const container = sculpting.containerAt(panelAt(position));
	if(container != (sculpting.into ? sculpting.into : sculpting.parent)) sculpting.setInto(container);
	const bool along = sculpting.into ? sculpting.intoHorizontal : sculpting.horizontal;
	std::size_t place = 0;
	for(const Panel* other : sculpting.among())
		if(comesBefore(other->screenBounds(), position, along)) ++place;
	sculpting.drop = place;
	requestLayout(); // again: panelAt() laid the window out before the target and the place changed
}

// A left press on a part starts a drag of it (with Shift, a stroke of the eraser; on a handle, a resize; on a part
// its parent places by offsets, a placement), and a press on the bar runs its button; the release ends it: so the
// whole click is sculpting's, and no release of it reaches the screen after the mode
void Window::sculptButton(const MouseButtonEvent& event) {
	if(event.button != MouseButton::Left) return;
	sculpting_->shift = event.mods.shift();
	if(event.action == Action::Press) sculptPress(event);
	else if(event.action == Action::Release) sculptRelease(event);
}

void Window::sculptPress(const MouseButtonEvent& event) {
	Sculpting& sculpting = *sculpting_;
	sculpting.refresh(treeGeneration_);
	if(sculpting.part && sculpting.parent) {
		if(const std::optional<SculptAction> action =
		       sculpting.layer->barActionAt(event.position, sculpting.part->isGhosted())) {
			sculptAct(*action);
			return;
		}
		for(const auto& [rect, dragged] : sculpting.handles())
			if(rect.contains(event.position)) {
				sculpting.grab = Sculpting::Grab::Resize;
				sculpting.edges = dragged;
				sculpting.from = wholeBox(*sculpting.part);
				sculpting.pressed = sculpting.part;
				sculpting.pressedAt = event.position;
				requestLayout();
				return;
			}
	}
	Panel* const over = sculpting.partOf(panelAt(event.position));
	requestLayout();
	if(event.mods.shift()) {
		sculpting.erasing = true;
		sculpting.painted.clear();
		if(over) sculpting.painted.push_back(over);
		return;
	}
	sculpting.setPart(over);
	sculpting.pressed = over;
	sculpting.pressedAt = event.position;
	sculpting.grab = sculpting.traits.placed ? Sculpting::Grab::Place : Sculpting::Grab::Move;
	if(over) sculpting.from = wholeBox(*over);
}

void Window::sculptRelease(const MouseButtonEvent& event) {
	Sculpting& sculpting = *sculpting_;
	requestLayout();
	if(std::exchange(sculpting.erasing, false)) {
		SculptGesture gesture{.action = SculptAction::Tuck};
		gesture.parts = sculpting.tucked(root_, std::exchange(sculpting.painted, {}));
		if(!gesture.parts.empty()) sculptGesture(std::move(gesture));
		return;
	}
	const bool dragged = sculpting.dragging, outside = sculpting.outside;
	const std::optional<std::size_t> drop = sculpting.drop;
	const std::optional<Rect> landed = sculpting.preview;
	const Sculpting::Grab grab = sculpting.grab;
	const unsigned edges = sculpting.edges;
	const Panel* const moved = sculpting.pressed;
	const Vec2 travel{event.position.x - sculpting.pressedAt.x, event.position.y - sculpting.pressedAt.y};
	const bool travelled = std::hypot(travel.x, travel.y) >= dragDistance;
	// what the release does is read first; the drag's state is dropped before the gesture (its into among it)
	SculptGesture gesture = drop ? sculpting.movedTo(*drop) : SculptGesture{};
	sculpting.cancel();
	if(!moved || moved != sculpting.part) return;
	if(!sculpting.parent) {
		if(travelled) noteSculpt("The top part can't move: it is the app itself.");
		return;
	}
	if(!dragged) {
		if(moved->isGhosted()) // a click on a tucked part, ghosted in its parent's drawer, brings it back
			sculptGesture({SculptAction::Untuck, {sculpting.part}, nullptr, nullptr, 0});
		return;
	}
	if(grab == Sculpting::Grab::Place || grab == Sculpting::Grab::Resize)
		sculptBoxed(grab == Sculpting::Grab::Resize, landed, edges);
	else sculptDropped(std::move(gesture), drop, outside, travel);
}

void Window::sculptBoxed(bool resized, std::optional<Rect> landed, unsigned edges) {
	Sculpting& sculpting = *sculpting_;
	const Rect was = wholeBox(*sculpting.part);
	if(!landed || (landed->left == was.left && landed->top == was.top && landed->right == was.right &&
	               landed->bottom == was.bottom)) {
		noteSculpt(resized ? "It keeps its size." : "It stays where it was.");
		return;
	}
	SculptGesture made{.action = resized ? SculptAction::Resize : SculptAction::Place, .parts = {sculpting.part}};
	std::tie(made.box, made.room) = sculpting.relative(*landed);
	made.width = resized && (edges & (edgeLeft | edgeRight)) != 0U;
	made.height = resized && (edges & (edgeTop | edgeBottom)) != 0U;
	sculptGesture(std::move(made));
}

void Window::sculptDropped(SculptGesture gesture, std::optional<std::size_t> drop, bool outside, Vec2 travel) {
	Sculpting& sculpting = *sculpting_;
	if(outside) {
		if(!sculpting.traits.cuttable) {
			noteSculpt("This part can't be cut out.");
			return;
		}
		const Rect was = sculpting.part->screenBounds();
		SculptGesture made{.action = SculptAction::CutOut, .parts = {sculpting.part}};
		made.at = Vec2{was.left + travel.x, was.top + travel.y};
		sculptGesture(std::move(made));
		return;
	}
	if(!drop) return;
	if(!gesture.into && sculpting.index() == drop) {
		noteSculpt("It stays where it was.");
		return;
	}
	sculptGesture(std::move(gesture));
}

void Window::sculptAct(SculptAction action) {
	Sculpting& sculpting = *sculpting_;
	if(!sculpting.part) return;
	if(!sculpting.parent) {
		noteSculpt(action == SculptAction::Remove   ? "The top part can't be removed: it is the app itself."
		           : action == SculptAction::CutOut ? "The top part is the app itself: it can't be cut out."
		                                            : "The top part can't be put away: it is the app itself.");
		return;
	}
	if(action == SculptAction::CutOut && !sculpting.traits.cuttable) {
		noteSculpt("This part can't be cut out.");
		return;
	}
	SculptGesture gesture{action, {sculpting.part}, nullptr, nullptr, 0};
	if(action == SculptAction::CutOut) {
		const Rect box = sculpting.part->screenBounds();
		gesture.at = Vec2{box.left, box.top};
	}
	sculptGesture(std::move(gesture));
}

void Window::sculptKey(const KeyEvent& event) {
	Sculpting& sculpting = *sculpting_;
	const Key key = event.key;
	if(key == Key::LeftShift || key == Key::RightShift) { // a placement snaps again, a corner lets the ratio go
		sculpting.shift = event.action != Action::Release;
		if(!sculpting.dragging || sculpting.grab == Sculpting::Grab::Move) return;
		const Vec2 travel{sculpting.lastAt.x - sculpting.pressedAt.x, sculpting.lastAt.y - sculpting.pressedAt.y};
		if(sculpting.grab == Sculpting::Grab::Place) sculpting.place(travel);
		else sculpting.resize(travel);
		requestLayout();
		return;
	}
	if(event.action != Action::Press) return;
	sculpting.refresh(treeGeneration_);
	if(key == Key::Escape) {
		sculpting.cancel();
		requestLayout();
	} else if(sculpting.pressed || sculpting.erasing) {
		return; // a press under way keeps its part and its place: only Escape drops it
	} else if(key == Key::Tab) {
		if(sculpting.setPart(sculpting.cycled(root_, !event.mods.shift()))) requestLayout();
	} else if(sculpting.part) {
		sculptPartKey(event);
	}
}

void Window::sculptPartKey(const KeyEvent& event) {
	const Sculpting& sculpting = *sculpting_;
	const Key key = event.key;
	const bool command = (event.mods.bits & detail::commandModifier) != 0;
	const bool arrow = key == Key::Left || key == Key::Right || key == Key::Up || key == Key::Down;
	if(key == Key::Delete || key == Key::Backspace) {
		if(sculpting.parent && sculpting.part->isGhosted()) sculptAct(SculptAction::Untuck);
		else sculptAct(event.mods.shift() ? SculptAction::Tuck : SculptAction::Remove);
	} else if((key == Key::Enter || key == Key::KeypadEnter) && command) {
		sculptAct(SculptAction::CutOut);
	} else if(arrow && event.mods.alt()) {
		sculptArrow(event);
	}
}

void Window::sculptArrow(const KeyEvent& event) {
	Sculpting& sculpting = *sculpting_;
	const bool later = event.key == Key::Right || event.key == Key::Down;
	if(!sculpting.parent) {
		noteSculpt("The top part can't move: it is the app itself.");
	} else if(event.mods.shift()) {
		Panel* const next = sculpting.hop(root_, later);
		if(!next) {
			noteSculpt("No " + std::string(later ? "later " : "earlier ") + sculpting.kindWord() + " to move it into.");
			return;
		}
		sculpting.setInto(next);
		const SculptGesture gesture = sculpting.movedTo(later ? 0U : sculpting.intoParts.size());
		sculpting.setInto(nullptr);
		sculptGesture(gesture);
	} else if(const std::optional<std::size_t> place = sculpting.stepped(event.key, event.mods)) {
		sculptGesture(sculpting.movedTo(*place));
	} else if(sculpting.siblings.size() < 2U) {
		noteSculpt("It is alone in its " + sculpting.kindWord() + ".");
	} else {
		noteSculpt(std::string(later ? "Already last" : "Already first") + " in its " + sculpting.kindWord() + ".");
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
		sculpting.traits = {};
		sculpting.dragging = false;
		sculpting.drop.reset();
		sculpting.preview.reset();
		sculpting.guides.clear();
		requestLayout();
	}
	if(sculpting.into == &panel || std::ranges::find(sculpting.intoParts, &panel) != sculpting.intoParts.end()) {
		sculpting.into = nullptr;
		sculpting.intoParts.clear();
		sculpting.drop.reset();
		requestLayout();
	}
	std::erase_if(sculpting.holds, [&](const auto& known) { return known.first == &panel; });
	if(sculpting.pressed == &panel) sculpting.pressed = nullptr;
	std::erase(sculpting.painted, &panel);
	for(SculptGesture& gesture : sculpting.pending) {
		std::erase(gesture.parts, &panel);
		if(gesture.before == &panel) gesture.before = nullptr;
		if(gesture.after == &panel) gesture.after = nullptr;
		if(gesture.into == &panel) gesture.parts.clear(); // where it went is gone: the gesture is dropped
	}
}

} // namespace affresco
