/// @file
/// The engine's record of a drawing (sketchRecord(), describeSketch()), the landed check (landed()), and
/// Runtime::keepPick(), Runtime::sketch() and
/// Runtime::sketchFor(), what a host asks of the engine's records. Nothing here evaluates a binding, reads the state
/// or copies what a panel shows: a record says where the person drew, in the terms the document is written in.

#include "Sketches.hpp"

#include "Engine.hpp"
#include "Places.hpp"
#include "pick/Picks.hpp"

#include "affresco/format/Runtime.hpp"
#include "affresco/render/Window.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

constexpr std::size_t maxIdBytes = 32;   ///< Room kept in a record for the id the table gives it ("id": "pick-<n>").

/// A rectangle as a record gives it: `[left, top, width, height]`, in whole window units.
/// @param rect The rectangle.
/// @return The list.
json boundsOf(Rect rect) {
	return {std::lround(rect.left), std::lround(rect.top), std::lround(rect.right - rect.left),
	        std::lround(rect.bottom - rect.top)};
}

/// A point as a region of no size, for what lies under it.
/// @param point The point.
/// @return The region.
Rect regionAt(Vec2 point) { return {point.x, point.y, point.x, point.y}; }

/// A pick record as a part of a drawing: the drawing says its revision once, and a part has no id of its own.
/// @param record A record describePick() or the places made.
/// @return It without "id", "revision" and "proposal".
json asPart(json record) {
	if(!record.is_object()) return record;
	for(const char* key : {"id", "revision", "proposal"}) record.erase(key);
	return record;
}

/// The parts of a list as parts of a drawing (asPart()).
/// @param parts The list; anything else reads as none.
/// @return `[part]`.
json partsOf(json parts) {
	if(!parts.is_array()) return json::array();
	for(json& part : parts) part = asPart(std::move(part));
	return parts;
}

/// The places of a list, their containers as parts of a drawing (asPart()).
/// @param places The list; anything else reads as none.
/// @return `[place]`.
json placesOf(json places) {
	if(!places.is_array()) return json::array();
	for(json& place : places)
		if(place.is_object() && place.contains("container")) place["container"] = asPart(std::move(place["container"]));
	return places;
}

/// Adds a list to a mark, if it has anything.
/// @param mark The mark's record.
/// @param key The key.
/// @param list The list.
void addListed(json& mark, const char* key, json list) {
	if(list.is_array() && !list.empty()) mark[key] = std::move(list);
}

/// Whether a mark marks a region: a box, an ellipse, a place marked with the keys.
/// @param shape The mark's shape.
/// @return Whether it does.
bool marksRegion(MarkShape shape) {
	return shape == MarkShape::Box || shape == MarkShape::Ellipse || shape == MarkShape::Place;
}

/// What an arrow's or a line's end is at: the region of another mark it lies in, the part under it, or the point.
/// @param drawn The drawing.
/// @param self The mark's index.
/// @param point The end.
/// @param reader What it reads of the tree.
/// @return `{"mark": i}`, a part's record, or `{"point": [x, y]}`.
json endAt(const Sketch& drawn, std::size_t self, Vec2 point, const SketchReader& reader) {
	const std::size_t marks = std::min(drawn.marks.size(), maxSketchMarks);
	for(std::size_t i = 0; i < marks; ++i)
		if(i != self && marksRegion(drawn.marks[i].shape) && drawn.marks[i].bounds.contains(point))
			return {{"mark", i}};
	if(json part = reader.partAt(point); part.is_object()) return asPart(std::move(part));
	return {{"point", {std::lround(point.x), std::lround(point.y)}}};
}

/// A region mark's places, the one in a keyboard mark's container first, and the parts it covers.
/// @param mark The mark.
/// @param reader What it reads of the tree.
/// @param described The mark's record: gets "places" and "parts".
void addRegion(const Mark& mark, const SketchReader& reader, json& described) {
	json places = placesOf(reader.places(mark.bounds));
	if(const std::string chosen = reader.containerOf(mark); !chosen.empty()) {
		const auto first = std::ranges::find_if(places, [&chosen](const json& place) {
			return place.is_object() && place.value("container", json::object()).value("node", "") == chosen;
		});
		if(first != places.end()) std::rotate(places.begin(), first, std::next(first));
	}
	addListed(described, "places", std::move(places));
	addListed(described, "parts", partsOf(reader.parts(mark.bounds)));
}

/// The parts a cross or a tick strikes: those it covers at least half of, or else the one under its middle (a tick's
/// corner).
/// @param mark The cross or the tick.
/// @param reader What it reads of the tree.
/// @return `[part]`.
json struckParts(const Mark& mark, const SketchReader& reader) {
	json parts = partsOf(reader.parts(mark.bounds));
	if(!parts.empty()) return parts;
	if(json part = reader.partAt(struckPoint(mark)); part.is_object()) parts.push_back(asPart(std::move(part)));
	return parts;
}

/// The node ink is written near: the part it covers most, or else the one under its middle.
/// @param mark The ink.
/// @param reader What it reads of the tree.
/// @return Its node ("#chart"), or null for none.
json nearNode(const Mark& mark, const SketchReader& reader) {
	const json parts = struckParts(mark, reader);
	if(parts.empty() || !parts[0].is_object()) return nullptr;
	return parts[0].value("node", json());
}

/// The record of one mark of a drawing (sketchRecord()).
/// @param drawn The drawing.
/// @param index The mark's index.
/// @param reader What it reads of the tree.
/// @return `{"shape", "bounds", ...}`.
json markRecord(const Sketch& drawn, std::size_t index, const SketchReader& reader) {
	const Mark& mark = drawn.marks[index];
	json described = {{"shape", shapeName(mark.shape)}, {"bounds", boundsOf(mark.bounds)}};
	switch(mark.shape) {
	case MarkShape::Box:
	case MarkShape::Ellipse:
	case MarkShape::Place:
		addRegion(mark, reader, described);
		break;
	case MarkShape::Line:
		addRegion(mark, reader, described);
		described["from"] = endAt(drawn, index, mark.from, reader);
		described["to"] = endAt(drawn, index, mark.to, reader);
		break;
	case MarkShape::Arrow:
		described["from"] = endAt(drawn, index, mark.from, reader);
		described["to"] = endAt(drawn, index, mark.to, reader);
		if(!described["to"].contains("mark"))
			addListed(described, "places", placesOf(reader.places(regionAt(mark.to))));
		break;
	case MarkShape::Cross:
	case MarkShape::Tick:
		addListed(described, "parts", struckParts(mark, reader));
		break;
	case MarkShape::Ink:
		if(json near = nearNode(mark, reader); near.is_string()) described["near"] = std::move(near);
		break;
	}
	return described;
}

/* Fitting a record to its size */

/// Whether a record, its id to come included, is within maxSketchRecordBytes.
/// @param record The record.
/// @return Whether it is.
bool fits(const json& record) { return record.dump().size() + maxIdBytes <= maxSketchRecordBytes; }

/// Drops every mark's alternative places: the first reading of each stays.
/// @param marks The marks.
void dropAlternatives(json& marks) {
	for(json& mark : marks)
		if(mark.contains("places") && mark["places"].size() > 1) mark["places"] = json::array({mark["places"][0]});
}

/// Drops what parts say of their bindings and handlers, in every mark: where they are and what they are stay.
/// @param marks The marks.
void dropWritten(json& marks) {
	const auto plain = [](json& part) {
		if(!part.is_object()) return;
		part.erase("bindings");
		part.erase("handlers");
	};
	for(json& mark : marks) {
		if(mark.contains("parts"))
			for(json& part : mark["parts"]) plain(part);
		if(mark.contains("places"))
			for(json& place : mark["places"])
				if(place.is_object() && place.contains("container")) plain(place["container"]);
		for(const char* end : {"from", "to"})
			if(mark.contains(end)) plain(mark[end]);
	}
}

/// Drops the last mark, and the ends that pointed at it.
/// @param marks The marks; not empty.
void dropLastMark(json& marks) {
	marks.erase(marks.size() - 1);
	for(json& mark : marks)
		for(const char* end : {"from", "to"})
			if(mark.contains(end) && mark[end].is_object() && mark[end].value("mark", marks.size()) >= marks.size())
				mark.erase(end);
}

/// A record within maxSketchRecordBytes: alternatives go first, then what parts say of their bindings, then the
/// last marks.
/// @param record The record.
/// @return It, or null if even its ink alone is too large.
json fitted(json record) {
	json& marks = record["marks"];
	if(!fits(record)) dropAlternatives(marks);
	if(!fits(record)) dropWritten(marks);
	while(!fits(record) && !marks.empty()) dropLastMark(marks);
	return fits(record) ? record : json();
}

/* The landed check */

/// What a drawing named: the places' containers and the parts, each by node and by a program's definition.
struct Named {
	std::vector<std::string> containers; ///< "#id"s and definitions' addresses.
	std::vector<std::string> parts;      ///< "#id"s and definitions' addresses.
};

/// Adds what a record names: its node, if it has an id, and its source's address, for a program's definition.
/// @param record A part's or a container's record.
/// @param into The list.
void addNames(const json& record, std::vector<std::string>& into) {
	if(!record.is_object()) return;
	const json node = record.value("node", json());
	if(node.is_string() && node.get_ref<const std::string&>().starts_with('#')) into.push_back(node.get<std::string>());
	const json source = record.value("source", json());
	if(source.is_object() && source.value("address", json()).is_string()) into.push_back(source["address"]);
}

/// What a drawing's record names (landed()).
/// @param record The record.
/// @return The containers and the parts.
Named namedBy(const json& record) {
	Named named;
	for(const json& mark : record.value("marks", json::array())) {
		if(!mark.is_object()) continue;
		for(const json& place : mark.value("places", json::array()))
			if(place.is_object()) addNames(place.value("container", json()), named.containers);
		for(const json& part : mark.value("parts", json::array())) addNames(part, named.parts);
		for(const char* end : {"from", "to"}) addNames(mark.value(end, json()), named.parts);
	}
	return named;
}

/// Whether a touch is of the state: the app's data, never a place.
/// @param touch A proposal's touch.
/// @return Whether it is.
bool ofState(std::string_view touch) { return touch == "/state" || touch.starts_with("/state/"); }

} // namespace

std::string_view shapeName(MarkShape shape) {
	switch(shape) {
	case MarkShape::Box:
		return "box";
	case MarkShape::Ellipse:
		return "ellipse";
	case MarkShape::Arrow:
		return "arrow";
	case MarkShape::Cross:
		return "cross";
	case MarkShape::Line:
		return "line";
	case MarkShape::Tick:
		return "tick";
	case MarkShape::Ink:
		return "ink";
	case MarkShape::Place:
		return "place";
	}
	return "ink";
}

json sketchRecord(const Sketch& drawn, const SketchReader& reader) {
	json record = reader.revision.is_object() ? reader.revision : json::object();
	record["kind"] = "sketch";
	record["window"] = {std::lround(drawn.window.x), std::lround(drawn.window.y)};
	json marks = json::array();
	for(std::size_t i = 0; i < std::min(drawn.marks.size(), maxSketchMarks); ++i)
		marks.push_back(markRecord(drawn, i, reader));
	record["marks"] = std::move(marks);
	record["words"] = false; // handwriting is never read: the words are the ones the person types
	record["ink"] = inkPath(drawn.strokes);
	return fitted(std::move(record));
}

json describeSketch(Engine& engine, const Sketch& drawn) {
	SketchReader reader;
	reader.places = [&engine](Rect region) { return placesFor(engine, region); };
	reader.parts = [&engine](Rect region) { return partsUnder(engine, region); };
	reader.partAt = [&engine](Vec2 point) { return partAt(engine, point); };
	reader.containerOf = [&engine](const Mark& mark) -> std::string {
		if(mark.shape != MarkShape::Place || !mark.container) return {};
		const json record = describePick(engine, *mark.container);
		return record.is_object() ? record.value("node", std::string()) : std::string();
	};
	reader.revision = {{"revision", engine.versions.head().number}};
	if(const std::optional<int> proposal = engine.versions.previewing()) reader.revision["proposal"] = *proposal;
	return sketchRecord(drawn, reader);
}

json withoutInk(json record) {
	if(record.is_object()) record.erase("ink");
	return record;
}

bool isSketch(const json& record) { return record.is_object() && record.value("kind", json()) == "sketch"; }

Panel* panelOfNode(const Engine& engine, std::string_view node) {
	if(!engine.window || !node.starts_with('#') || node.size() == 1) return nullptr;
	return engine.window->root().findById(node.substr(1));
}

Vec2 struckPoint(const Mark& mark) {
	if(mark.shape == MarkShape::Tick) return mark.from;
	return {(mark.bounds.left + mark.bounds.right) / 2.0f, (mark.bounds.top + mark.bounds.bottom) / 2.0f};
}

json landed(const json& record, std::span<const std::string> touches, const BuiltTree& tree) {
	const Named named = namedBy(record);
	const auto nodes = [](std::string_view a, std::string_view b) { return a.starts_with('#') && b.starts_with('#'); };
	const auto reaches = [&](const std::string& touch) {
		const bool inContainer = std::ranges::any_of(named.containers, [&](const std::string& container) {
			// A place is a spot among the container's own children, so a node it holds directly lands there; deeper
			// nodes don't (a drawing's wider places, such as the page around a sidebar, would hold the whole app).
			return touch == container || (tree.holder && nodes(touch, container) && tree.holder(touch) == container);
		});
		return inContainer || std::ranges::any_of(named.parts, [&](const std::string& part) {
			       if(touch == part) return true;
			       if(!nodes(touch, part)) return false;
			       return (tree.inside && tree.inside(touch, part)) || (tree.holder && tree.holder(part) == touch);
		       });
	};
	bool inside = false;
	std::size_t outside = 0;
	for(const std::string& touch : touches) {
		if(ofState(touch)) continue;
		const bool reached = reaches(touch);
		inside = inside || reached;
		if(!reached) ++outside;
	}
	return {{"inside", inside}, {"outside", outside}};
}

BuiltTree builtTree(Engine& engine) {
	BuiltTree tree;
	tree.inside = [&engine](std::string_view node, std::string_view container) {
		const Panel* panel = panelOfNode(engine, node);
		const Panel* outer = panelOfNode(engine, container);
		if(!panel || !outer) return false;
		for(panel = panel->parent(); panel; panel = panel->parent())
			if(panel == outer) return true;
		return false;
	};
	tree.holder = [&engine](std::string_view node) -> std::string {
		const Panel* panel = panelOfNode(engine, node);
		for(panel = panel ? panel->parent() : nullptr; panel; panel = panel->parent())
			if(!panel->id().empty() && engine.reconciler.recordOf(panel)) return "#" + panel->id();
		return {};
	};
	return tree;
}

/* What a host asks of the engine's records */

std::optional<std::string> Runtime::keepPick(const Panel& panel) {
	json record = describePick(engine(), panel);
	if(!record.is_object()) return std::nullopt;
	return engine().picks.add(std::move(record))["id"].get<std::string>();
}

std::optional<json> Runtime::sketch(std::string_view id) const {
	if(const json* kept = engine().picks.find(id); kept && isSketch(*kept)) return *kept;
	return engine().asks.sketch(id);
}

std::optional<json> Runtime::sketchFor(int proposal) const { return engine().asks.sketchFor(proposal); }

} // namespace affresco::format
