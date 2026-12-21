/// @file
/// The engine's record of a drawing (sketchRecord(), describeSketch()), what a place reads as while the person draws
/// (placeCaption(), previewOf()), the landed check (landed()), and Runtime::keepPick(), Runtime::sketch() and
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
constexpr std::size_t maxNameBytes = 80; ///< A name in a caption is cut to this many bytes.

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

/// The parts a cross strikes: those it covers at least half of, or else the one under its middle.
/// @param mark The cross.
/// @param reader What it reads of the tree.
/// @return `[part]`.
json struckParts(const Mark& mark, const SketchReader& reader) {
	json parts = partsOf(reader.parts(mark.bounds));
	if(!parts.empty()) return parts;
	const Vec2 middle{(mark.bounds.left + mark.bounds.right) / 2.0f, (mark.bounds.top + mark.bounds.bottom) / 2.0f};
	if(json part = reader.partAt(middle); part.is_object()) parts.push_back(asPart(std::move(part)));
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

/* Captions and previews */

/// An id in words for a caption: "doneColumn" and "done-column" read "Done column".
/// @param id The id.
/// @return The words.
std::string idInWords(std::string_view id) {
	std::string words;
	for(std::size_t i = 0; i < id.size(); ++i) {
		const auto c = static_cast<unsigned char>(id[i]);
		const bool upper = std::isupper(c) != 0, afterLower = i > 0 && std::islower(id[i - 1]) != 0;
		if(c == '-' || c == '_') words += ' ';
		else if(upper && afterLower) words += ' ' + std::string(1, static_cast<char>(std::tolower(c)));
		else words += static_cast<char>(c);
	}
	if(!words.empty()) words[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(words[0])));
	return cutToCharacter(std::move(words), maxNameBytes);
}

/// A node's name for a caption: its id in words, or else its type.
/// @param node "#id" or anything else.
/// @param type The node's type, or empty.
/// @return The name.
std::string nameOf(const json& node, std::string_view type) {
	if(node.is_string() && node.get_ref<const std::string&>().starts_with('#'))
		return idInWords(std::string_view(node.get_ref<const std::string&>()).substr(1));
	if(type.empty()) return "the screen";
	return idInWords(type);
}

/// A number of a place, read as a count from 1.
/// @param place The place.
/// @param key The key ("index", "of", "row", "column").
/// @return The count, or std::nullopt if the place has no such number.
std::optional<long long> counted(const json& place, const char* key) {
	const auto found = place.find(key);
	if(found == place.end() || !found->is_number_integer()) return std::nullopt;
	return found->get<long long>() + 1;
}

/// A place's relation to the parts beside it, in words: "after X", "at the start", "between two items" and so on.
/// @param place The place.
/// @param relation Its relation ("start", "end", "between", "beside"); any other gives none.
/// @return The words; empty for none.
std::string besideWords(const json& place, std::string_view relation) {
	const json after = place.value("after", json()), before = place.value("before", json());
	if(relation == "end") return after.is_string() ? "after " + nameOf(after, {}) : "at the end";
	if(relation == "start") return before.is_string() ? "before " + nameOf(before, {}) : "at the start";
	if(relation == "between")
		return after.is_string() && before.is_string() ? "after " + nameOf(after, {}) + ", before " + nameOf(before, {})
		                                               : "between two items"; // a new item of a list names no node
	if(relation == "beside") return "beside " + nameOf(place.value("beside", after), {});
	return {};
}

/// Where in its container a place is, in words: next to which parts, which of how many, or which corner.
/// @param place The place.
/// @return The words; empty for none.
std::string whereIn(const json& place) {
	const std::string relation = place.value("relation", std::string());
	if(relation == "anchor") return place.value("edges", std::string());
	std::string where = besideWords(place, relation);
	if(const auto row = counted(place, "row"), column = counted(place, "column"); row && column)
		return (where.empty() ? "" : where + ", ") + "row " + std::to_string(*row) + ", column " +
		       std::to_string(*column);
	if(const auto index = counted(place, "index"), of = counted(place, "of"); !where.empty() && index && of)
		where += " (" + std::to_string(*index) + " of " + std::to_string(*of) + ")"; // with the one to come
	return where;
}

/// The panel a node is built as, in the engine's window.
/// @param engine The runtime.
/// @param node "#id"; anything else names none.
/// @return The panel, or nullptr.
Panel* panelOf(const Engine& engine, std::string_view node) {
	if(!engine.window || !node.starts_with('#') || node.size() == 1) return nullptr;
	return engine.window->root().findById(node.substr(1));
}

/// The shown panel with this id whose frame holds a point, depth first: a repeat builds one panel per item, all with
/// the node's id, and the one the person drew in is the one under the drawing.
/// @param panel Where to look (it and its descendants).
/// @param id The id.
/// @param at The point, in window units.
/// @return The panel, or nullptr.
const Panel* panelWithIdAt(const Panel& panel, std::string_view id, Vec2 at) {
	if(!panel.isVisible() || !panel.frame().contains(at)) return nullptr;
	if(panel.id() == id) return &panel;
	for(const auto& child : panel.children())
		if(const Panel* found = panelWithIdAt(*child, id, at)) return found;
	return nullptr;
}

/// A place's container's frame: the bounds its record gives, or else its panel's (the one under the drawing when
/// several have its id).
/// @param engine The runtime.
/// @param container The container's record.
/// @param at A point of the region the place was read from, in window units.
/// @return The frame; empty for none.
Rect outlineOf(const Engine& engine, const json& container, Vec2 at) {
	const json bounds = container.value("bounds", json());
	if(bounds.is_array() && bounds.size() == 4 && std::ranges::all_of(bounds, &json::is_number)) {
		const auto corner = [&bounds](std::size_t i) { return bounds[i].get<float>(); };
		return {corner(0), corner(1), corner(0) + corner(2), corner(1) + corner(3)};
	}
	const std::string node = container.value("node", std::string());
	const Panel* panel = engine.window && node.starts_with('#') && node.size() > 1
	                         ? panelWithIdAt(engine.window->root(), std::string_view(node).substr(1), at)
	                         : nullptr;
	if(!panel) panel = panelOf(engine, node);
	return panel ? panel->frame() : Rect{};
}

/// The line a place lands on between two parts of a row or a column: across the container, between the part it
/// comes after and the one it comes before.
/// @param engine The runtime.
/// @param place The place.
/// @param outline The container's frame.
/// @return The line, 2 units thick; empty for a place of another kind.
Rect insertionLine(const Engine& engine, const json& place, Rect outline) {
	const std::string axis = place.value("axis", std::string());
	if(axis != "column" && axis != "row") return {};
	const Panel* after = panelOf(engine, place.value("after", std::string()));
	const Panel* before = panelOf(engine, place.value("before", std::string()));
	if(!after && !before) return {};
	const bool column = axis == "column";
	const auto end = [column](const Rect& frame) { return column ? frame.bottom : frame.right; };
	const auto start = [column](const Rect& frame) { return column ? frame.top : frame.left; };
	const float at = after && before ? (end(after->frame()) + start(before->frame())) / 2.0f
	                 : after         ? end(after->frame())
	                                 : start(before->frame());
	if(column) return {outline.left, at - 1.0f, outline.right, at + 1.0f};
	return {at - 1.0f, outline.top, at + 1.0f, outline.bottom};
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
	reader.partAt = [&engine](Vec2 point) -> json {
		const Panel* const part = engine.window ? pickCandidate(engine, engine.window->panelAt(point)) : nullptr;
		return part ? describePick(engine, *part) : json();
	};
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

std::string placeCaption(const json& place) {
	if(!place.is_object() || !place.value("container", json()).is_object()) return {};
	const json& container = place["container"];
	std::string caption = "In " + nameOf(container.value("node", json()), container.value("type", std::string()));
	if(const std::string where = whereIn(place); !where.empty()) caption += " · " + where;
	return caption;
}

std::optional<PlacePreview> previewOf(Engine& engine, const Mark& mark) {
	if(mark.shape == MarkShape::Cross || mark.shape == MarkShape::Ink) return std::nullopt;
	const Rect region = mark.shape == MarkShape::Arrow ? regionAt(mark.to) : mark.bounds;
	const json places = placesFor(engine, region);
	if(!places.is_array() || places.empty() || !places[0].is_object()) return std::nullopt;
	const json& place = places[0];
	PlacePreview preview;
	preview.caption = placeCaption(place);
	preview.outline = outlineOf(engine, place.value("container", json::object()),
	                            {(region.left + region.right) / 2.0f, (region.top + region.bottom) / 2.0f});
	preview.line = insertionLine(engine, place, preview.outline);
	return preview;
}

Panel* placeContainer(Engine& engine, Panel* panel) {
	for(; panel; panel = panel->parent()) {
		if(!engine.reconciler.recordOf(panel)) continue;
		const auto children = panel->children();
		if(std::ranges::any_of(children,
		                       [&engine](const auto& child) { return engine.reconciler.recordOf(child.get()); }))
			return panel;
	}
	return nullptr;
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
		const Panel* panel = panelOf(engine, node);
		const Panel* outer = panelOf(engine, container);
		if(!panel || !outer) return false;
		for(panel = panel->parent(); panel; panel = panel->parent())
			if(panel == outer) return true;
		return false;
	};
	tree.holder = [&engine](std::string_view node) -> std::string {
		const Panel* panel = panelOf(engine, node);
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
