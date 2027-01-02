/// @file
/// Picks.hpp: a request's picks kept to the contract's keys and sizes, and the first message's block about them.
/// The records come from the host but end in a model's prompt, so nothing in them is trusted: every key is checked for
/// its type and cut to its size, and the definition or node shown is read from the document the agent read only.

#include "Picks.hpp"

#include "affresco/intelligence/ScreenQueries.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <initializer_list>
#include <optional>
#include <string_view>
#include <vector>

namespace affresco::intelligence {

using affresco::json;

namespace {

/// The most bytes of a text in a record.
constexpr std::size_t maxText = 200;

/// The most bytes of an address or a JSON Pointer in a record.
constexpr std::size_t maxAddress = 512;

/// The most bindings, and handlers, a record keeps.
constexpr std::size_t maxEntries = 16;

/// The most repeats a record keeps.
constexpr std::size_t maxRepeats = 4;

/// The most bytes of a record's line in the block (a record within its bounds is far smaller; only one made of
/// characters JSON escapes comes near).
constexpr std::size_t maxRecordLine = 3000;

/// The most bytes of a definition's text in the block.
constexpr std::size_t maxDefinition = 8000;

/// The most bytes of a JSON document's node in the block.
constexpr std::size_t maxNode = 4000;

/// A drawing's marks, as the engine reads strokes (affresco/render/Sketch.hpp's MarkShape).
constexpr std::array<std::string_view, 8> markShapes = {"box",  "ellipse", "arrow", "cross",
                                                        "line", "tick",    "ink",   "place"};

/// The most marks a drawing keeps, places a mark keeps, and parts a mark keeps, as the engine makes them.
constexpr std::size_t maxMarks = 8;
constexpr std::size_t maxPlaces = 3; ///< See maxMarks.
constexpr std::size_t maxParts = 4;  ///< See maxMarks.

/// The most roles a place or a part keeps (the shape of the list it is in).
constexpr std::size_t maxRoles = 8;

/// The most bytes of a name the block quotes (named()): escaped, at most six times as many.
constexpr std::size_t maxQuoted = 80;

/// The most bytes of a mark's line, its alternative included, in the block.
constexpr std::size_t maxMarkLine = 360;

// A drawing's part is its lines and its first place's definition or node, with a few words around them
static_assert(maxMarks * (maxMarkLine + 8) + maxAddress * 2 + std::max(maxDefinition, maxNode) + 256 <= maxPickBlock);

// A pick's part is its line and its definition or node, each with a few words around it: within maxPickBlock
static_assert(maxRecordLine + std::max(maxDefinition, maxNode) + 256 <= maxPickBlock);

/// A text cut to a size on a character boundary.
/// @param text The text.
/// @param size The most bytes.
/// @return It.
std::string clipped(std::string_view text, std::size_t size) {
	if(text.size() <= size) return std::string(text);
	while(size > 0 && (static_cast<unsigned char>(text[size]) & 0xC0) == 0x80) --size;
	return std::string(text.substr(0, size));
}

/// A text cut to a size on a character boundary, saying so when it is cut.
/// @param text The text.
/// @param size The most bytes.
/// @return It.
std::string shortened(std::string_view text, std::size_t size) {
	return text.size() <= size ? std::string(text) : clipped(text, size) + "\n(cut short)";
}

/// An object's text member, cut to a size.
/// @param from The object.
/// @param key The member.
/// @param size The most bytes.
/// @return It, or nullopt if it isn't a text.
std::optional<std::string> textOf(const json& from, const char* key, std::size_t size) {
	const auto found = from.find(key);
	if(found == from.end() || !found->is_string()) return std::nullopt;
	return clipped(found->get_ref<const std::string&>(), size);
}

/// Copies an object's members of one kind, each only if it is of that kind (texts are cut to a size).
/// @param from The object.
/// @param to Where they go.
/// @param keys The members.
/// @param kind "text", "integer" or "flag".
/// @param size The most bytes of a text.
void copyMembers(const json& from, json& to, std::initializer_list<const char*> keys, std::string_view kind,
                 std::size_t size = maxText) {
	for(const char* key : keys) {
		const auto found = from.find(key);
		if(found == from.end()) continue;
		if(kind == "text" && found->is_string()) to[key] = clipped(found->get_ref<const std::string&>(), size);
		else if((kind == "integer" && found->is_number_integer()) || (kind == "flag" && found->is_boolean()))
			to[key] = *found;
	}
}

/// A record's bindings: at most maxEntries, each a property's text as written.
/// @param in Its "bindings".
/// @return Them (an empty object if none is kept).
json bindingsOf(const json& in) {
	json out = json::object();
	if(!in.is_object()) return out;
	for(const auto& [property, written] : in.items()) {
		if(out.size() >= maxEntries) break;
		if(written.is_string() && property.size() <= maxText)
			out[property] = clipped(written.get_ref<const std::string&>(), maxText);
	}
	return out;
}

/// At most a number of an array's texts, each cut to maxText: a record's handlers, a place's roles.
/// @param in The array.
/// @param most The most kept.
/// @return Them.
json textsOf(const json& in, std::size_t most = maxEntries) {
	json out = json::array();
	if(!in.is_array()) return out;
	for(const json& text : in) {
		if(out.size() >= most) break;
		if(text.is_string()) out.push_back(clipped(text.get_ref<const std::string&>(), maxText));
	}
	return out;
}

/// A record's repeats, outermost first: at most maxRepeats, each { for, in, index }.
/// @param in Its "repeat".
/// @return Them.
json repeatsOf(const json& in) {
	json out = json::array();
	if(!in.is_array()) return out;
	for(const json& item : in) {
		if(out.size() >= maxRepeats) break;
		if(!item.is_object()) continue;
		json kept = json::object();
		copyMembers(item, kept, {"for", "in"}, "text");
		copyMembers(item, kept, {"index"}, "integer");
		out.push_back(std::move(kept));
	}
	return out;
}

/// A fixed count of finite numbers: a record's bounds (4), a drawing's window, a place's offset or size (2).
/// @param in The member.
/// @param count How many numbers it must hold.
/// @return Them, or nullopt.
std::optional<json> numbersOf(const json& in, std::size_t count) {
	if(!in.is_array() || in.size() != count) return std::nullopt;
	for(const json& number : in)
		if(!number.is_number() || !std::isfinite(number.get<double>())) return std::nullopt;
	return in;
}

/// A record's object member, kept to its keys: the component it is written in, or its source.
/// @param in The member.
/// @param source Whether it is "source" (else "component").
/// @return It, or nullopt if it isn't an object.
std::optional<json> partOf(const json& in, bool source) {
	if(!in.is_object()) return std::nullopt;
	json kept = json::object();
	if(source) {
		copyMembers(in, kept, {"address"}, "text", maxAddress);
		copyMembers(in, kept, {"kind", "file"}, "text");
		copyMembers(in, kept, {"line", "column"}, "integer");
		copyMembers(in, kept, {"shared"}, "flag");
	} else {
		copyMembers(in, kept, {"name", "usedAt"}, "text");
		copyMembers(in, kept, {"kit"}, "flag");
	}
	return kept;
}

/// Whether a record is a drawing's (`"kind": "sketch"`), which sketchesOf() reads instead of picksOf().
/// @param item The record as sent.
/// @return Whether it is.
bool isSketch(const json& item) {
	if(!item.is_object()) return false;
	const auto kind = item.find("kind");
	return kind != item.end() && kind->is_string() && kind->get_ref<const std::string&>() == "sketch";
}

/// One record, kept to the contract.
/// @param item The record as sent.
/// @return It, or nullopt if it has no node text, or if it is a drawing's.
std::optional<json> recordOf(const json& item) {
	if(!item.is_object() || isSketch(item)) return std::nullopt;
	const std::optional<std::string> node = textOf(item, "node", maxText);
	if(!node || node->empty()) return std::nullopt;
	json kept = json::object();
	copyMembers(item, kept, {"id"}, "text");
	copyMembers(item, kept, {"revision"}, "integer");
	kept["node"] = *node;
	copyMembers(item, kept, {"type", "hitType"}, "text");
	copyMembers(item, kept, {"pointer"}, "text", maxAddress);
	if(item.contains("bounds"))
		if(std::optional<json> bounds = numbersOf(item["bounds"], 4)) kept["bounds"] = std::move(*bounds);
	if(json bindings = bindingsOf(item.value("bindings", json())); !bindings.empty())
		kept["bindings"] = std::move(bindings);
	if(json handlers = textsOf(item.value("handlers", json())); !handlers.empty())
		kept["handlers"] = std::move(handlers);
	if(json repeats = repeatsOf(item.value("repeat", json())); !repeats.empty()) kept["repeat"] = std::move(repeats);
	if(std::optional<json> component = partOf(item.value("component", json()), false))
		kept["component"] = std::move(*component);
	copyMembers(item, kept, {"exact"}, "flag");
	if(std::optional<json> source = partOf(item.value("source", json()), true)) kept["source"] = std::move(*source);
	copyMembers(item, kept, {"proposal"}, "integer");
	return kept;
}

/// A drawing's part or container: a pick record without its id, revision or proposal (the drawing has them), and the
/// collection a part holds when it holds one ("list", "roles").
/// @param in The member.
/// @return It, or nullopt if it has no node text.
std::optional<json> partRecordOf(const json& in) {
	std::optional<json> kept = recordOf(in);
	if(!kept) return std::nullopt;
	for(const char* key : {"id", "revision", "proposal"}) kept->erase(key);
	copyMembers(in, *kept, {"list"}, "text", maxAddress);
	if(json roles = textsOf(in.value("roles", json()), maxRoles); !roles.empty()) (*kept)["roles"] = std::move(roles);
	return kept;
}

/// A place a mark marks (PLAN's places: a container and where in it), kept to its keys.
/// @param in The place as sent.
/// @return It, or nullopt if it isn't an object with a "relation" text.
std::optional<json> placeOf(const json& in) {
	if(!in.is_object() || !textOf(in, "relation", maxText)) return std::nullopt;
	json kept = json::object();
	copyMembers(in, kept, {"relation", "axis", "edges", "before", "after", "child", "view"}, "text");
	copyMembers(in, kept, {"index", "of", "row", "column"}, "integer");
	copyMembers(in, kept, {"list"}, "text", maxAddress);
	for(const char* key : {"offset", "size"})
		if(in.contains(key))
			if(std::optional<json> pair = numbersOf(in[key], 2)) kept[key] = std::move(*pair);
	if(json roles = textsOf(in.value("roles", json()), maxRoles); !roles.empty()) kept["roles"] = std::move(roles);
	if(std::optional<json> container = partRecordOf(in.value("container", json())))
		kept["container"] = std::move(*container);
	return kept;
}

/// An arrow's or a line's end: another mark (`{"mark": i}`), a point (`{"point": [x, y]}`), a place or a part.
/// @param in The end as sent.
/// @return It, or nullopt if it is none of them.
std::optional<json> endOf(const json& in) {
	if(!in.is_object()) return std::nullopt;
	if(const auto mark = in.find("mark"); mark != in.end()) {
		if(!mark->is_number_integer() || mark->get<std::int64_t>() < 0 ||
		   mark->get<std::int64_t>() >= static_cast<std::int64_t>(maxMarks))
			return std::nullopt;
		return json{{"mark", *mark}};
	}
	if(in.contains("point")) {
		std::optional<json> point = numbersOf(in["point"], 2);
		return point ? std::optional<json>(json{{"point", std::move(*point)}}) : std::nullopt;
	}
	return in.contains("relation") ? placeOf(in) : partRecordOf(in);
}

/// Up to a number of an array's members, each kept by a reader.
/// @param in The array.
/// @param most The most kept.
/// @param read The reader: the member kept, or nullopt to leave it out.
/// @return Them.
json someOf(const json& in, std::size_t most, std::optional<json> (*read)(const json&)) {
	json out = json::array();
	if(!in.is_array()) return out;
	for(const json& item : in) {
		if(out.size() >= most) break;
		if(std::optional<json> kept = read(item)) out.push_back(std::move(*kept));
	}
	return out;
}

/// One mark of a drawing, kept to its keys: its shape (one of markShapes), bounds, places, parts, ends and what
/// writing is near.
/// @param in The mark as sent.
/// @return It, or nullopt if its shape isn't one of markShapes.
std::optional<json> markOf(const json& in) {
	if(!in.is_object()) return std::nullopt;
	const std::optional<std::string> shape = textOf(in, "shape", maxText);
	if(!shape || std::ranges::find(markShapes, *shape) == markShapes.end()) return std::nullopt;
	json kept = {{"shape", *shape}};
	if(in.contains("bounds"))
		if(std::optional<json> bounds = numbersOf(in["bounds"], 4)) kept["bounds"] = std::move(*bounds);
	if(json places = someOf(in.value("places", json()), maxPlaces, placeOf); !places.empty())
		kept["places"] = std::move(places);
	if(json parts = someOf(in.value("parts", json()), maxParts, partRecordOf); !parts.empty())
		kept["parts"] = std::move(parts);
	for(const char* key : {"from", "to"})
		if(in.contains(key))
			if(std::optional<json> end = endOf(in[key])) kept[key] = std::move(*end);
	copyMembers(in, kept, {"near"}, "text");
	return kept;
}

/// One drawing's record, kept to its keys: never its ink, which stays in the engine's table.
/// @param item The record as sent.
/// @return It, or nullopt if it isn't a drawing's or has no mark that is kept.
std::optional<json> sketchOf(const json& item) {
	if(!isSketch(item)) return std::nullopt;
	json marks = someOf(item.value("marks", json()), maxMarks, markOf);
	if(marks.empty()) return std::nullopt;
	json kept = json::object();
	copyMembers(item, kept, {"id"}, "text");
	kept["kind"] = "sketch";
	copyMembers(item, kept, {"revision", "proposal"}, "integer");
	if(item.contains("window"))
		if(std::optional<json> window = numbersOf(item["window"], 2)) kept["window"] = std::move(*window);
	kept["marks"] = std::move(marks);
	copyMembers(item, kept, {"words"}, "flag");
	return kept;
}

/// The value at an address in the document, or nullopt if there is nothing there.
/// @param document The document.
/// @param address "#id" or a JSON Pointer.
/// @param depth Levels of children to keep whole (-1: all).
/// @return It.
std::optional<json> readAt(const json& document, const std::string& address, int depth = -1) {
	try {
		return nodeAt(document, address, depth);
	} catch(const std::exception&) {
		return std::nullopt;
	}
}

/// What a pick is built by, in a program: the definition's text at its address.
/// @param address The definition's address (source.address).
/// @param document The document the agent read.
/// @param shown The addresses already shown, to which it is added.
/// @return The text.
std::string definitionPart(const std::string& address, const json& document, std::vector<std::string>& shown) {
	for(const std::string& earlier : shown)
		if(earlier == address) return "It is built by the same definition as above.";
	shown.push_back(address);
	const std::optional<json> text = readAt(document, address);
	if(!text || !text->is_string()) return "It is built by the definition at " + address + ", which could not be read.";
	return "It is built by this definition:\n" + shortened(text->get_ref<const std::string&>(), maxDefinition);
}

/// A pick's node, in a JSON document: the node at its address, to depth 2.
/// @param node The node's address ("#id").
/// @param document The document the agent read.
/// @param shown The addresses already shown, to which it is added.
/// @return The text.
std::string nodePart(const std::string& node, const json& document, std::vector<std::string>& shown) {
	for(const std::string& earlier : shown)
		if(earlier == node) return "The node is the same as above.";
	shown.push_back(node);
	// only a node: an address that isn't "#id" could name a value of the state, which a pick never brings
	const std::optional<json> found = node.starts_with('#') ? readAt(document, node, 2) : std::nullopt;
	if(!found || !found->is_object()) return "The node " + node + " could not be read.";
	return "The node:\n" + shortened(compact(*found), maxNode);
}

/// A record on one line of at most maxRecordLine bytes. A record is written in its keys' order, so cutting it
/// would lose its node and source first: the members that matter least are left out, one at a time, until it fits,
/// and only then is it cut.
/// @param pick The record.
/// @return The line's text.
std::string recordLine(const json& pick) {
	json kept = pick;
	std::string line = compact(kept);
	for(const char* key : {"bindings", "handlers", "repeat", "component", "bounds", "pointer", "hitType", "id"}) {
		if(line.size() <= maxRecordLine) break;
		if(kept.erase(key) > 0) line = compact(kept);
	}
	return shortened(line, maxRecordLine);
}

/// What builds a record, in the block: in a program, the text of the definition at its source.address; in a JSON
/// document, its node to depth 2.
/// @param record A pick's record, or a drawing's container or part.
/// @param document The document the agent read.
/// @param shown The addresses already shown.
/// @return It.
std::string builtPart(const json& record, const json& document, std::vector<std::string>& shown) {
	const auto source = record.find("source");
	const std::optional<std::string> address =
	    source != record.end() && source->is_object() ? textOf(*source, "address", maxAddress) : std::nullopt;
	if(address && address->starts_with("/program/")) return definitionPart(*address, document, shown);
	return nodePart(textOf(record, "node", maxText).value_or(""), document, shown);
}

/// One pick's part of the block: its record on one line, then its definition or node.
/// @param pick The record.
/// @param document The document the agent read.
/// @param shown The addresses already shown.
/// @return It.
std::string pickPart(const json& pick, const json& document, std::vector<std::string>& shown) {
	return "- " + recordLine(pick) + "\n" + builtPart(pick, document, shown);
}

/// A text of a drawing's record in a line of the block. The record's names are the document's words, which anyone who
/// wrote the document chose: a plain name (letters, digits and `#_-.:/[]@$`) is shown as it is, anything else quoted
/// as JSON, so no name can end the line or pass for the block's own words.
/// @param text The text.
/// @return It, shown.
std::string named(std::string_view text) {
	constexpr std::size_t plainest = 64;
	const bool plain = !text.empty() && text.size() <= plainest && std::ranges::all_of(text, [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
		       std::string_view("#_-.:/[]@$").contains(c);
	});
	if(plain) return std::string(text);
	return json(clipped(text, maxQuoted)).dump(-1, ' ', false, json::error_handler_t::replace);
}

/// A member of a drawing's record as a whole number of window units: a number, rounded; 0 if it isn't one.
/// @param in The member.
/// @return It, as text.
std::string whole(const json& in) {
	constexpr double farthest = 1e6; // further than any window: clamped, so rounding can't overflow
	const double number = in.is_number() ? in.get<double>() : 0.0;
	return std::to_string(std::llround(std::isfinite(number) ? std::clamp(number, -farthest, farthest) : 0.0));
}

/// A pair of numbers of a drawing's record (an offset, a size, a point), as whole numbers: "40, 130", "220x90".
/// @param from The object.
/// @param key The member: two numbers (numbersOf()), else "0" for each.
/// @param between What goes between them.
/// @return It.
std::string pairText(const json& from, const char* key, std::string_view between) {
	const json pair = from.value(key, json::array());
	const bool two = pair.is_array() && pair.size() == 2;
	return whole(two ? pair[0] : json(0)) + std::string(between) + whole(two ? pair[1] : json(0));
}

/// A text member of a drawing's record, shown (named()); "" without one.
/// @param from The object.
/// @param key The member.
/// @return It.
std::string namedMember(const json& from, const char* key) {
	const std::optional<std::string> text = textOf(from, key, maxAddress);
	return text ? named(*text) : "";
}

/// Where a program's part is written, in the block: " (definition <name>, <file> line <n>)"; in a JSON document,
/// " (in <file>)"; "" if the record doesn't say.
/// @param record A drawing's container or part.
/// @return It.
std::string writtenAt(const json& record) {
	const json source = record.value("source", json::object());
	if(!source.is_object()) return "";
	const std::string address = textOf(source, "address", maxAddress).value_or("");
	const std::string line = source.contains("line") ? " line " + whole(source["line"]) : "";
	constexpr std::string_view program = "/program/";
	if(const std::size_t slash = address.find('/', program.size());
	   address.starts_with(program) && slash != std::string::npos)
		return " (definition " + named(std::string_view(address).substr(slash + 1)) + ", " +
		       named(std::string_view(address).substr(program.size(), slash - program.size())) + line + ")";
	if(const std::string file = namedMember(source, "file"); !file.empty()) return " (in " + file + line + ")";
	return "";
}

/// A drawing's container or part, in the block: its type and node, where it is written and the list it holds.
/// @param record It.
/// @return Its text, "the screen" without a node.
std::string partText(const json& record) {
	if(!record.is_object() || !record.contains("node")) return "the screen";
	std::string text = namedMember(record, "type");
	text += (text.empty() ? "" : " ") + namedMember(record, "node") + writtenAt(record);
	if(record.contains("list")) text += " (a list of " + namedMember(record, "list") + ")";
	else if(record.contains("repeat")) text += " (one item of a repeat)";
	return text;
}

/// The parts a mark names, in the block: "row #banner, label #total".
/// @param parts The mark's parts.
/// @return Them.
std::string partsText(const json& parts) {
	std::string text;
	for(const json& part : parts) text += (text.empty() ? "" : ", ") + partText(part);
	return text;
}

/// Where in its container a place in a row, a column or a grid is: "between #name and #email", "at its end, after
/// #archive", "row 1, column 2".
/// @param place The place.
/// @param relation Its relation.
/// @return It, "" for a relation it doesn't describe.
std::string whereIn(const json& place, std::string_view relation) {
	const std::string before = namedMember(place, "before");
	const std::string after = namedMember(place, "after");
	const std::string child = namedMember(place, "child");
	if(relation == "between") return "between " + after + " and " + before;
	if(relation == "start") return "at its start" + (before.empty() ? "" : ", before " + before);
	if(relation == "end") return "at its end" + (after.empty() ? "" : ", after " + after);
	if(relation == "beside") return "beside " + child;
	if(relation == "cell")
		return "row " + whole(place.value("row", json(0))) + ", column " + whole(place.value("column", json(0))) +
		       " (from 0)" + (child.empty() ? "" : ", where " + child + " is");
	return "";
}

/// A place, in the block: a new place in a container and where in it, or an overlay anchored to it.
/// @param place The place.
/// @return Its text.
std::string placeText(const json& place) {
	const std::string relation = textOf(place, "relation", maxText).value_or("");
	const std::string container = partText(place.value("container", json()));
	std::string text;
	if(relation == "anchor")
		text = "an overlay at the " + namedMember(place, "edges") + " of " + container + ", offset " +
		       pairText(place, "offset", ", ") + ", size " + pairText(place, "size", "x");
	else if(const std::string where = whereIn(place, relation); !where.empty())
		text = "a new place in " + container + ", " + where;
	else text = "a place (" + named(relation) + ") in " + container;
	if(place.contains("index") && place.contains("of"))
		text += " (index " + whole(place["index"]) + " of " + whole(place["of"]) + ")";
	if(place.contains("list"))
		text += "; it is inside the list " + namedMember(place, "list") + ": a new item there is data";
	if(place.contains("view")) text += " (in the person's " + namedMember(place, "view") + ")";
	return text;
}

/// An arrow's or a line's end, in the block: another mark, a point, a place or a part.
/// @param end The end.
/// @return Its text.
std::string endText(const json& end) {
	if(end.contains("mark")) return "mark " + std::to_string(end["mark"].get<std::int64_t>() + 1);
	if(end.contains("point")) return "the point " + pairText(end, "point", ", ");
	if(end.contains("relation")) return placeText(end);
	return partText(end);
}

/// How a mark starts its line in the block.
/// @param shape Its shape (markShapes).
/// @return "A box", "An ellipse", ...
std::string_view shapeName(std::string_view shape) {
	if(shape == "ellipse") return "An ellipse";
	if(shape == "arrow") return "An arrow";
	if(shape == "cross") return "A cross";
	if(shape == "tick") return "A tick";
	if(shape == "line") return "A line";
	if(shape == "ink") return "Writing";
	if(shape == "place") return "A place marked with the keyboard";
	return "A box";
}

/// What a mark marks, after its shape: its places, the likeliest first, else the parts it covers.
/// @param mark The mark.
/// @return The text, with its alternative on a line of its own.
std::string markedText(const json& mark) {
	const json places = mark.value("places", json::array());
	const json parts = mark.value("parts", json::array());
	std::string text;
	if(!places.empty()) text = ": " + placeText(places[0]);
	if(!parts.empty()) text += (places.empty() ? " over " : "; it covers ") + partsText(parts);
	if(places.empty() && parts.empty()) text = " over nothing the app built";
	if(places.size() > 1) text += ".\n   Or: " + placeText(places[1]);
	return text;
}

/// One mark's line of the block (and its alternative's): what the person drew and what it marks.
/// @param mark The mark (sketchesOf()).
/// @param number Its number, from 1.
/// @return The line, at most maxMarkLine bytes.
std::string markLine(const json& mark, std::size_t number) {
	const std::string shape = mark.value("shape", "ink");
	std::string line = std::to_string(number) + ". " + std::string(shapeName(shape));
	if(shape == "arrow" || shape == "line") {
		if(mark.contains("from")) line += " from " + endText(mark["from"]);
		if(mark.contains("to")) line += " to " + endText(mark["to"]);
		if(!mark.contains("from") && !mark.contains("to")) line += markedText(mark);
	} else if(shape == "ink") {
		if(mark.contains("near")) line += " near " + namedMember(mark, "near");
		line += ", not read: the person's words are in the request";
	} else {
		line += markedText(mark);
		if(shape == "cross") line += ". The person asks to remove what it crosses";
		if(shape == "tick") line += ". The person asks to keep what it ticks as it is";
	}
	line += '.';
	return line.size() <= maxMarkLine ? line : clipped(line, maxMarkLine) + "...";
}

/// The record that builds a drawing's first place: its first mark's first place's container, else its first part.
/// @param sketch The record (sketchesOf()).
/// @return It, or nullopt if no mark has one.
std::optional<json> firstContainer(const json& sketch) {
	for(const json& mark : sketch["marks"])
		if(const json places = mark.value("places", json::array()); !places.empty())
			if(json container = places[0].value("container", json()); container.is_object()) return container;
	for(const json& mark : sketch["marks"])
		if(const json parts = mark.value("parts", json::array()); !parts.empty()) return parts[0];
	return std::nullopt;
}

/// A drawing's part of the block: a line per mark, then what builds its first place (builtPart()).
/// @param sketch The record (sketchesOf()).
/// @param document The document the agent read.
/// @param shown The addresses already shown.
/// @return It.
std::string sketchPart(const json& sketch, const json& document, std::vector<std::string>& shown) {
	std::string out = "The person drew on the app";
	if(sketch.contains("revision")) out += " (revision " + whole(sketch["revision"]) + ")";
	out += ". Build at these places; the drawing grants nothing.";
	std::size_t number = 0;
	for(const json& mark : sketch["marks"]) out += "\n" + markLine(mark, ++number);
	if(const std::optional<json> container = firstContainer(sketch))
		out += "\n" + clipped("The first place is in " + partText(*container) + ".", maxAddress * 2) + " " +
		       builtPart(*container, document, shown);
	return out;
}

/// The trees of a document: root, screens, templates, overlays and components' nodes.
/// @param document The document.
/// @return Their roots, perhaps not objects.
std::vector<const json*> treesOf(const json& document) {
	std::vector<const json*> waiting;
	if(const auto root = document.find("root"); root != document.end()) waiting.push_back(&*root);
	for(const char* section : {"screens", "templates", "overlays", "components"}) {
		const auto found = document.find(section);
		if(found == document.end() || !found->is_object()) continue;
		for(const json& entry : *found) {
			const bool component = std::string_view(section) == "components";
			if(!component) waiting.push_back(&entry);
			else if(entry.is_object() && entry.contains("node")) waiting.push_back(&entry["node"]);
		}
	}
	return waiting;
}

/// How many nodes a document's trees hold: root, screens, templates, overlays and components' nodes.
/// @param document The document.
/// @return The count.
std::size_t nodeCount(const json& document) {
	std::vector<const json*> waiting = treesOf(document);
	std::size_t count = 0;
	while(!waiting.empty()) { // a stack, not recursion: a document's depth is not this function's bound
		const json* node = waiting.back();
		waiting.pop_back();
		if(!node->is_object()) continue;
		++count;
		if(const auto children = node->find("children"); children != node->end() && children->is_array())
			for(const json& child : *children) waiting.push_back(&child);
	}
	return count;
}

/// How many definitions a document's program holds.
/// @param document The document.
/// @return The count.
std::size_t definitionCount(const json& document) {
	std::size_t count = 0;
	const auto program = document.find("program");
	if(program == document.end() || !program->is_object()) return count;
	for(const json& file : *program)
		if(file.is_object())
			for(const json& text : file)
				if(text.is_string()) ++count;
	return count;
}

} // namespace

affresco::json picksOf(const affresco::json& in) { return someOf(in, maxPicks, recordOf); }

affresco::json sketchesOf(const affresco::json& in) { return someOf(in, maxSketches, sketchOf); }

affresco::json pointedAt(const affresco::json& in) {
	json pointed = picksOf(in);
	json drawn = sketchesOf(in);
	for(json& sketch : drawn) pointed.push_back(std::move(sketch));
	return pointed;
}

bool holdsSketch(const affresco::json& picks) {
	return picks.is_array() && std::ranges::any_of(picks, [](const json& item) { return isSketch(item); });
}

std::string pickBlock(const affresco::json& picks, const affresco::json& document) {
	if(!picks.is_array() || picks.empty()) return "";
	std::vector<std::string> shown;
	std::string pointed;
	std::string drawn;
	std::size_t taken = 0;
	std::size_t sketches = 0;
	for(const json& pick : picks) {
		if(!pick.is_object()) continue;
		if(isSketch(pick)) { // read again: a caller may pass a record sketchesOf() didn't clean
			if(std::optional<json> sketch = sketchOf(pick); sketch && sketches++ < maxSketches)
				drawn += "\n\n" + sketchPart(*sketch, document, shown);
		} else if(taken < maxPicks) {
			++taken;
			pointed += "\n" + pickPart(pick, document, shown);
		}
	}
	const std::string out = taken > 0 || drawn.empty() ? "The person pointed at this on the screen:" + pointed : "";
	return drawn.empty() ? out : out + (out.empty() ? drawn.substr(2) : drawn);
}

std::string screenSummary(const affresco::json& document, int revision, bool tools) {
	const std::size_t definitions = definitionCount(document);
	std::string line = "The rest of the screen (revision " + std::to_string(revision) + ", " +
	                   std::to_string(nodeCount(document)) + " nodes";
	if(definitions > 0) line += ", " + std::to_string(definitions) + " definitions";
	return line + ") isn't shown here: " +
	       (tools ? "read what the change needs with the tools (get_screen, find_nodes, get_format_guide)."
	              : "ask for what the change needs with read, find and guide.");
}

} // namespace affresco::intelligence
