/// @file
/// placesFor(), partsUnder() and an arrow's ends: regions drawn on the window as places and parts of the built tree.
/// Geometry is the panels' as last laid out (window units through Panel::toLocal()); what names a node is its pick
/// record (describePick()), cut short.

#include "Places.hpp"

#include "Collections.hpp"
#include "ViewEngine.hpp"
#include "Picks.hpp"

#include "affresco/render/Drawer.hpp"
#include "affresco/render/Panel.hpp"
#include "affresco/render/Stack.hpp"
#include "affresco/render/Window.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

/// A rectangle's area, 0 when it is empty.
/// @param rect The rectangle.
/// @return Its area.
float areaOf(const Rect& rect) noexcept { return std::max(rect.width(), 0.0f) * std::max(rect.height(), 0.0f); }

/// The area two rectangles share.
/// @param first One.
/// @param second The other.
/// @return The area, 0 when they don't meet.
float overlapOf(const Rect& first, const Rect& second) noexcept {
	return areaOf({std::max(first.left, second.left), std::max(first.top, second.top),
	               std::min(first.right, second.right), std::min(first.bottom, second.bottom)});
}

/// A rectangle's centre.
/// @param rect The rectangle.
/// @return Its centre.
Vec2 centreOf(const Rect& rect) noexcept { return {(rect.left + rect.right) / 2.0f, (rect.top + rect.bottom) / 2.0f}; }

/// Whether a region covers at least half of what a panel shows of itself.
/// @param panel The panel.
/// @param region The region, in window units.
/// @return true if it does (never for a panel that shows nothing).
bool covers(const Panel& panel, const Rect& region) noexcept {
	const Rect shown = panel.screenBounds();
	const float own = areaOf(shown);
	return own > 0.0f && overlapOf(shown, region) * 2.0f >= own;
}

/// Whether a panel built from a node holds children where something can go: a row, a column, a grid, a free panel,
/// or any node with children of its own in the document.
/// @param engine The runtime.
/// @param panel The panel.
/// @return true if it is one.
bool isContainer(ViewEngine& engine, const Panel& panel) {
	const Record* record = engine.reconciler.recordOf(&panel);
	if(!record) return false;
	return dynamic_cast<const Stack*>(&panel) || dynamic_cast<const Grid*>(&panel) || record->type == "panel" ||
	       record->managed > 0;
}

/// Whether a panel was built by a repeat, as one of its items.
/// @param engine The runtime.
/// @param panel The panel.
/// @return true if it was.
bool isItem(ViewEngine& engine, const Panel& panel) {
	const Record* record = engine.reconciler.recordOf(&panel);
	return record && record->node && record->node->repeat;
}

/// The shown child of a panel under a point, the topmost first.
/// @param panel The panel.
/// @param point In window units.
/// @return The child, or nullptr.
const Panel* childAt(const Panel& panel, Vec2 point) noexcept {
	for(const auto& child : panel.children() | std::views::reverse) // the last drawn is on top
		if(child->isVisible() && child->screenBounds().contains(point)) return child.get();
	return nullptr;
}

/// The nearest container above a panel.
/// @param engine The runtime.
/// @param panel The panel.
/// @return It, or nullptr.
const Panel* containerAbove(ViewEngine& engine, const Panel& panel) {
	for(const Panel* at = panel.parent(); at; at = at->parent())
		if(isContainer(engine, *at)) return at;
	return nullptr;
}

/// The children a container places, as Stack::indexAt() counts them: visible, neither overlays nor tucked, no Drawer.
/// @param panel The container.
/// @return Them, in order.
std::vector<const Panel*> shownChildren(const Panel& panel) {
	std::vector<const Panel*> shown;
	for(const auto& child : panel.children())
		if(child->isVisible() && !child->isOverlay() && !child->isTucked() && !dynamic_cast<const Drawer*>(child.get()))
			shown.push_back(child.get());
	return shown;
}

/// A pick record cut to what names a node: node, type, source, and when they apply exact (false), repeat, lens and
/// item, and for the panel of a collection its address and roles.
/// @param engine The runtime.
/// @param panel The panel.
/// @return The record, or null when no node built it.
json briefOf(ViewEngine& engine, const Panel& panel) {
	json full = describePick(engine, panel);
	if(!full.is_object()) return nullptr;
	json brief = json::object();
	for(const char* key : {"node", "type", "source", "repeat", "lens", "item"})
		if(full.contains(key)) brief[key] = std::move(full[key]);
	if(!full.value("exact", true)) brief["exact"] = false;
	return brief;
}

/// The node that built a panel, as a pick record names it ("#email").
/// @param engine The runtime.
/// @param panel The panel.
/// @return Its name, or null when no node built that panel itself.
json nodeOf(ViewEngine& engine, const Panel& panel) {
	if(!engine.reconciler.recordOf(&panel)) return nullptr;
	const json full = describePick(engine, panel);
	return full.is_object() ? full.value("node", json()) : json();
}

/// What the region's centre lies in, walked from the window's root down the topmost shown children.
struct Under {
	const Panel* container = nullptr; ///< The deepest container a node built, past none the region covers.
	const Panel* top = nullptr;       ///< The outermost panel a node built: the screen's root.
};

/// Walks down to the deepest container holding a region's centre, stopping at a part the region covers.
/// @param engine The runtime, built.
/// @param region The region, in window units.
/// @return What it found.
Under underCentre(ViewEngine& engine, const Rect& region) {
	Under under;
	const Panel& root = engine.window->root();
	const Vec2 centre = centreOf(region);
	for(const Panel* panel = &root; panel; panel = childAt(*panel, centre)) {
		if(!engine.reconciler.recordOf(panel)) continue;
		if(!under.top) under.top = panel;
		if(panel != &root && covers(*panel, region)) break; // a part the region covers is no place
		if(isContainer(engine, *panel)) under.container = panel;
	}
	return under;
}

/// The words of an anchor's edges, from where a centre falls in thirds of a box.
/// @param box The container's content box.
/// @param centre The region's centre.
/// @param rightToLeft Whether the container mirrors its children: left and right then swap.
/// @return The vertical and the horizontal word ("top", "center", "bottom"; "left", "center", "right").
std::pair<std::string_view, std::string_view> edgesOf(const Rect& box, Vec2 centre, bool rightToLeft) {
	const float third = box.width() / 3.0f, rowThird = box.height() / 3.0f;
	std::string_view across = "center";
	if(centre.x < box.left + third) across = rightToLeft ? "right" : "left";
	else if(centre.x > box.right - third) across = rightToLeft ? "left" : "right";
	std::string_view down = "center";
	if(centre.y < box.top + rowThird) down = "top";
	else if(centre.y > box.bottom - rowThird) down = "bottom";
	return {down, across};
}

/// The distance along one axis from a box's named edge to a region's same edge, or between their centres.
/// @param word The edge's word ("left", "right", "top", "bottom" or "center"), as on screen.
/// @param box The box's start and end on the axis.
/// @param region The region's start and end on the axis.
/// @return The distance, rounded.
long offsetAlong(std::string_view word, std::pair<float, float> box, std::pair<float, float> region) {
	if(word == "left" || word == "top") return std::lround(region.first - box.first);
	if(word == "right" || word == "bottom") return std::lround(box.second - region.second);
	return std::lround((region.first + region.second - box.first - box.second) / 2.0f);
}

/// A region read as an anchor in a container: its nearest corner or edge, the offset from it and its size, in the
/// container's layout units (its content box, scrolled).
/// @param container The container.
/// @param region The region, in window units.
/// @return The place, without its container.
json anchorPlace(const Panel& container, const Rect& region) {
	const std::optional<Vec2> start = container.toLocal({region.left, region.top});
	const std::optional<Vec2> end = container.toLocal({region.right, region.bottom});
	const Rect local = start && end ? Rect{std::min(start->x, end->x), std::min(start->y, end->y),
	                                       std::max(start->x, end->x), std::max(start->y, end->y)}
	                                : Rect{};
	const Rect& frame = container.frame();
	const Rect& inset = container.contentInset();
	const Vec2 scroll = container.scrollOffset();
	const Rect box{frame.left + inset.left - scroll.x, frame.top + inset.top - scroll.y,
	               frame.right - inset.right - scroll.x, frame.bottom - inset.bottom - scroll.y};
	const bool mirrored = container.rightToLeft();
	const auto [down, across] = edgesOf(box, centreOf(local), mirrored);
	const std::string_view seen = !mirrored || across == "center" ? across : across == "left" ? "right" : "left";
	const std::string edges =
	    down == "center" && across == "center" ? std::string("center") : std::string(down) + " " + std::string(across);
	return {{"relation", "anchor"},
	        {"edges", edges},
	        {"offset",
	         {offsetAlong(seen, {box.left, box.right}, {local.left, local.right}),
	          offsetAlong(down, {box.top, box.bottom}, {local.top, local.bottom})}},
	        {"size", {std::lround(local.width()), std::lround(local.height())}}};
}

/// The shown child of a column whose vertical span holds a height, else the nearest.
/// @param shown The column's shown children (not empty).
/// @param y The height, in window units.
/// @return Its index among them.
std::size_t childBeside(const std::vector<const Panel*>& shown, float y) {
	std::size_t nearest = 0;
	float best = -1.0f;
	for(std::size_t i = 0; i < shown.size(); ++i) {
		const Rect bounds = shown[i]->screenBounds();
		const float distance = y < bounds.top ? bounds.top - y : y > bounds.bottom ? y - bounds.bottom : 0.0f;
		if(best < 0.0f || distance < best) {
			best = distance;
			nearest = i;
		}
	}
	return nearest;
}

/// Whether a point is past the far edge of every shown child of a column (their right, or left right to left).
/// @param column The column.
/// @param shown Its shown children.
/// @param point In window units.
/// @return true if it is, and there are children.
bool isBeside(const Stack& column, const std::vector<const Panel*>& shown, Vec2 point) {
	if(column.direction() != Direction::Column || shown.empty()) return false;
	return std::ranges::all_of(shown, [&](const Panel* child) {
		const Rect bounds = child->screenBounds();
		return column.rightToLeft() ? point.x < bounds.left : point.x > bounds.right;
	});
}

/// The place at an index among a stack's shown children: its relation, axis, index, count, and the nodes on either
/// side.
/// @param engine The runtime.
/// @param stack The stack.
/// @param shown Its shown children.
/// @param index The index (at most their count).
/// @return The place, without its container.
json indexPlace(ViewEngine& engine, const Stack& stack, const std::vector<const Panel*>& shown, std::size_t index) {
	const std::size_t count = shown.size();
	index = std::min(index, count);
	json place = {{"relation", index == 0       ? "start"
	                           : index == count ? "end"
	                                            : "between"},
	              {"axis", stack.direction() == Direction::Row ? "row" : "column"},
	              {"index", index},
	              {"of", count}};
	if(index > 0)
		if(json after = nodeOf(engine, *shown[index - 1U]); after.is_string()) place["after"] = std::move(after);
	if(index < count)
		if(json before = nodeOf(engine, *shown[index]); before.is_string()) place["before"] = std::move(before);
	return place;
}

/// A region read in a row or a column: beside a column's children, or an index among them.
/// @param engine The runtime.
/// @param stack The stack.
/// @param region The region, in window units.
/// @return The place, without its container.
json stackPlace(ViewEngine& engine, const Stack& stack, const Rect& region) {
	const std::vector<const Panel*> shown = shownChildren(stack);
	const Vec2 centre = centreOf(region);
	if(!isBeside(stack, shown, centre)) return indexPlace(engine, stack, shown, stack.indexAt(centre));
	const std::size_t index = childBeside(shown, centre.y);
	json place = {{"relation", "beside"}, {"axis", "column"}, {"index", index}, {"of", shown.size()}};
	if(json child = nodeOf(engine, *shown[index]); child.is_string()) place["child"] = std::move(child);
	return place;
}

/// A region read in a container: an index in a stack, a cell in a grid, else an anchor.
/// @param engine The runtime.
/// @param container The container.
/// @param region The region, in window units.
/// @return The place, without its container.
json readIn(ViewEngine& engine, const Panel& container, const Rect& region) {
	if(const auto* stack = dynamic_cast<const Stack*>(&container)) return stackPlace(engine, *stack, region);
	if(const auto* grid = dynamic_cast<const Grid*>(&container))
		if(const std::optional<Grid::Cell> cell = grid->cellAt(centreOf(region))) {
			json place = {{"relation", "cell"}, {"row", cell->row}, {"column", cell->column}};
			if(cell->child)
				if(json child = nodeOf(engine, *cell->child); child.is_string()) place["child"] = std::move(child);
			return place;
		}
	return anchorPlace(container, region);
}

/// A list a place is in: the panel that holds its items, where it is written and its shape's roles.
struct ListOf {
	const Panel* holder = nullptr; ///< The panel the items are built in (a repeat's parent, or a lens's root).
	std::string address{};         ///< Where the collection is written.
	json roles = json::array();    ///< Its shape's roles, by name.
};

/// The list a container is in: the container itself when a repeat builds its children, else the nearest item above
/// it's parent.
/// @param engine The runtime.
/// @param container The deepest container under the region's centre.
/// @return The list's holder, or std::nullopt outside any repeat.
std::optional<ListOf> listHolding(ViewEngine& engine, const Panel& container) {
	const auto children = container.children();
	if(std::ranges::any_of(children, [&](const auto& child) { return isItem(engine, *child); }))
		return ListOf{&container};
	for(const Panel* at = &container; at && at->parent(); at = at->parent())
		if(isItem(engine, *at)) {
			const Panel* holder = isContainer(engine, *at->parent()) ? at->parent() : containerAbove(engine, *at);
			if(holder) return ListOf{holder};
		}
	return std::nullopt;
}

/// Fills a list's address and roles from the screen's collections, else from the repeat's `in` as written.
/// @param engine The runtime.
/// @param list The list, its holder set; its address set already for a lens.
void describeList(ViewEngine& engine, ListOf& list) {
	for(shapes::Found& found : shapes::findCollections(engine)) {
		const bool holds = std::ranges::find(found.holders, list.holder) != found.holders.end();
		if(!(list.address.empty() ? holds : found.collection.address == list.address)) continue;
		list.address = found.collection.address;
		for(const auto& [role, field] : found.collection.shape.roles) list.roles.push_back(role);
		return;
	}
	if(!list.address.empty()) return;
	for(const auto& child : list.holder->children())
		if(const Record* record = engine.reconciler.recordOf(child.get());
		   record && record->node && record->node->repeat) {
			const json& written = record->node->own["repeat"];
			const json in = written.is_object() ? written.value("in", json()) : json();
			list.address = in.is_string() ? in.get<std::string>() : in.dump();
			return;
		}
}

/// A new item of a list: where among its items the region falls (start, between or end), never a node's index.
/// @param list The list.
/// @param region The region, in window units.
/// @return The place, without its container.
json listPlace(const ListOf& list, const Rect& region) {
	json place = {{"relation", "between"}};
	if(const auto* stack = dynamic_cast<const Stack*>(list.holder)) {
		const std::size_t count = shownChildren(*stack).size();
		const std::size_t index = std::min(stack->indexAt(centreOf(region)), count);
		place = {{"relation", index == 0       ? "start"
		                      : index == count ? "end"
		                                       : "between"},
		         {"axis", stack->direction() == Direction::Row ? "row" : "column"}};
	}
	place["list"] = list.address;
	if(!list.roles.empty()) place["roles"] = list.roles;
	return place;
}

/// A place's first reading, and the container its alternatives start from.
struct Reading {
	json place;                       ///< The place, its container in.
	const Panel* container = nullptr; ///< The container read.
};

/// The first reading inside a lens: a new item of the collection the lens shows, in the nearest container written
/// in the screen's own document.
/// @param engine The runtime.
/// @param hit Where the lens is.
/// @param region The region, in window units.
/// @return The reading, or std::nullopt when no such container holds the lens.
std::optional<Reading> lensReading(ViewEngine& engine, const LensLayer::Hit& hit, const Rect& region) {
	const Panel* container = containerAbove(engine, *hit.root);
	while(container && engine.lenses.hitAt(*container)) container = containerAbove(engine, *container);
	if(!container) return std::nullopt;
	ListOf list{hit.root, hit.address};
	describeList(engine, list);
	json place = listPlace(list, region);
	place["container"] = briefOf(engine, *container);
	place["view"] = "lens";
	return Reading{std::move(place), container};
}

/// The first reading of a region: in a lens, a list, or the deepest container; else the screen's root as an anchor.
/// @param engine The runtime, built.
/// @param region The region, in window units.
/// @return The reading, or std::nullopt over nothing a node built.
std::optional<Reading> firstReading(ViewEngine& engine, const Rect& region) {
	const Under under = underCentre(engine, region);
	const Panel* container = under.container;
	if(!container) {
		if(!under.top) return std::nullopt;
		return Reading{anchorPlace(*under.top, region), under.top};
	}
	if(engine.lenses.active())
		if(const std::optional<LensLayer::Hit> hit = engine.lenses.hitAt(*container))
			if(std::optional<Reading> lensed = lensReading(engine, *hit, region)) return lensed;
	json place;
	if(std::optional<ListOf> list = listHolding(engine, *container)) {
		describeList(engine, *list);
		container = list->holder;
		place = listPlace(*list, region);
	} else place = readIn(engine, *container, region);
	return Reading{std::move(place), container};
}

/// Puts a container in a place, and the view it is in when it is a form's.
/// @param engine The runtime.
/// @param place The place.
/// @param container The container.
/// @return false if no node built the container.
bool putContainer(ViewEngine& engine, json& place, const Panel& container) {
	const json full = describePick(engine, container);
	if(!full.is_object()) return false;
	if(full.value("pointer", std::string()).starts_with("/forms/")) place["view"] = "form";
	place["container"] = briefOf(engine, container);
	return true;
}

/// The alternatives to a first reading: the region read in the container's parent, then as an anchor in the
/// container; each with its container named, the first reading's view carried.
/// @param engine The runtime.
/// @param container The container the first reading is in.
/// @param region The region, in window units.
/// @param view The first reading's view, or null.
/// @return The alternatives that could be named.
std::vector<json> alternativesTo(ViewEngine& engine, const Panel& container, const Rect& region, const json& view) {
	std::vector<json> alternatives;
	if(const Panel* parent = containerAbove(engine, container)) {
		json place = readIn(engine, *parent, region);
		if(putContainer(engine, place, *parent)) alternatives.push_back(std::move(place));
	}
	json anchor = anchorPlace(container, region);
	if(putContainer(engine, anchor, container)) alternatives.push_back(std::move(anchor));
	if(!view.is_null())
		for(json& alternative : alternatives) alternative["view"] = view;
	return alternatives;
}

/// Collects the built panels a region covers, without looking inside one: a part has no part.
/// @param engine The runtime.
/// @param region The region, in window units.
/// @return Each one's covered area and record, in tree order.
std::vector<std::pair<float, json>> coveredParts(ViewEngine& engine, const Rect& region) {
	const Panel* root = &engine.window->root();
	std::vector<std::pair<float, json>> found;
	std::vector<const Panel*> pending{root};
	while(!pending.empty()) {
		const Panel* panel = pending.back();
		pending.pop_back();
		if(panel != root && engine.reconciler.recordOf(panel) && covers(*panel, region)) {
			if(json brief = briefOf(engine, *panel); brief.is_object()) {
				found.emplace_back(overlapOf(panel->screenBounds(), region), std::move(brief));
				continue;
			}
		}
		for(const auto& child : panel->children() | std::views::reverse) // so the first child is taken first
			if(child->isVisible() && overlapOf(child->screenBounds(), region) > 0.0f) pending.push_back(child.get());
	}
	return found;
}

} // namespace

json placesFor(ViewEngine& engine, Rect region, std::size_t most) {
	json places = json::array();
	if(!engine.window || most == 0) return places;
	std::optional<Reading> first = firstReading(engine, region);
	if(!first) return places;
	if(!first->place.contains("container") && !putContainer(engine, first->place, *first->container)) return places;
	const json view = first->place.value("view", json());
	places.push_back(std::move(first->place));
	std::vector<json> alternatives = alternativesTo(engine, *first->container, region, view);
	for(json& alternative : alternatives)
		if(std::ranges::find(places, alternative) == places.end()) places.push_back(std::move(alternative));
	while(places.size() > std::min(most, maxPlacesPerMark)) places.erase(places.size() - 1U);
	return places;
}

json partsUnder(ViewEngine& engine, Rect region) {
	json parts = json::array();
	if(!engine.window) return parts;
	std::vector<std::pair<float, json>> found = coveredParts(engine, region);
	std::ranges::stable_sort(found, std::ranges::greater{}, &std::pair<float, json>::first);
	for(auto& [area, record] : found)
		if(parts.size() < maxPartsPerMark && std::ranges::find(parts, record) == parts.end())
			parts.push_back(std::move(record));
	return parts;
}

json placeIn(ViewEngine& engine, const Panel& container, std::size_t index) {
	json place = nullptr;
	if(const auto* stack = dynamic_cast<const Stack*>(&container))
		place = indexPlace(engine, *stack, shownChildren(*stack), index);
	else place = {{"relation", "anchor"}};
	if(!putContainer(engine, place, container)) return nullptr;
	return place;
}

json arrowTail(ViewEngine& engine, Vec2 tail) {
	if(!engine.window) return nullptr;
	const Panel* root = &engine.window->root();
	const Panel* part = nullptr;
	for(const Panel* panel = root; panel; panel = childAt(*panel, tail))
		if(panel != root && engine.reconciler.recordOf(panel)) part = panel;
	if(part && !dynamic_cast<const Stack*>(part) && !dynamic_cast<const Grid*>(part) &&
	   engine.reconciler.recordOf(part)->managed == 0)
		return briefOf(engine, *part);
	json places = placesFor(engine, {tail.x, tail.y, tail.x, tail.y}, 1U);
	return places.empty() ? json() : std::move(places[0]);
}

json arrowHead(ViewEngine& engine, const Sketch& sketch, std::size_t arrow) {
	if(arrow >= sketch.marks.size()) return nullptr;
	const Vec2 head = sketch.marks[arrow].to;
	std::optional<std::size_t> inside;
	for(std::size_t i = 0; i < sketch.marks.size(); ++i) {
		const Mark& mark = sketch.marks[i];
		if(i == arrow || (mark.shape != MarkShape::Box && mark.shape != MarkShape::Ellipse)) continue;
		if(!mark.bounds.contains(head)) continue;
		if(!inside || areaOf(mark.bounds) < areaOf(sketch.marks[*inside].bounds)) inside = i;
	}
	if(inside) return {{"mark", *inside}};
	json places = placesFor(engine, {head.x, head.y, head.x, head.y}, 1U);
	return places.empty() ? json() : std::move(places[0]);
}

} // namespace affresco::format
