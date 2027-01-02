/// @file
/// What the person pointed at or drew: the records cleaned, and where a definition is written (PointedAt.hpp). Their
/// lines are in PickLines.cpp.

#include "bridge/PointedAt.hpp"

#include "bridge/Text.hpp"

#include <affresco/mcp/ScreenQueries.hpp>

#include <algorithm>
#include <array>
#include <exception>
#include <string_view>
#include <utility>

namespace affresco::mcp {

namespace {

constexpr std::size_t longestText = 512; ///< Bytes of any text in a record: an id, a pointer, a binding, an address.
constexpr std::size_t mostEach = 16;     ///< Bindings and handlers a record keeps, each, as the engine makes it.
constexpr std::size_t mostRepeats = 4;   ///< Repeats a record keeps, the innermost ones.
constexpr std::size_t mostMarks = 8;     ///< Marks a drawing keeps.
constexpr std::size_t mostPlaces = 3;    ///< Places a mark keeps.
constexpr std::size_t mostParts = 4;     ///< Parts a mark keeps.
constexpr std::size_t mostRoles = 8;     ///< Role names a place or a part keeps: the shape of the list it is in.
constexpr std::size_t inkBytes = 4096;   ///< Bytes of a drawing's ink given; longer ink is dropped, never cut.

/// The shapes a mark may have, as the engine names them.
constexpr std::array<std::string_view, 8> markShapes{"box", "ellipse", "arrow", "cross", "line", "tick", "ink", "place"};

/// Gives a member's clean value, or null to leave it out.
using Reader = json (*)(const json&);
/// The members a record keeps, each with its reader, in the order they are written.
using Fields = std::vector<std::pair<const char*, Reader>>;

/// Keeps a text, cut to longestText bytes, never inside a character.
/// @param value The value.
/// @return It, or null if it isn't a text.
json textOf(const json& value) {
	if(!value.is_string()) return {};
	const std::string& text = value.get_ref<const std::string&>();
	std::size_t end = std::min(text.size(), longestText);
	while(end > 0 && end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80) --end;
	return text.substr(0, end);
}

/// Keeps a whole number.
/// @param value The value.
/// @return It, or null.
json wholeOf(const json& value) { return value.is_number_integer() ? value : json(); }

/// Keeps true or false.
/// @param value The value.
/// @return It, or null.
json flagOf(const json& value) { return value.is_boolean() ? value : json(); }

/// Keeps a list of some numbers.
/// @param value The value.
/// @return It, or null.
template <std::size_t Count> json numbersOf(const json& value) {
	const bool numbers = value.is_array() && value.size() == Count &&
	                     std::ranges::all_of(value, [](const json& item) { return item.is_number(); });
	return numbers ? value : json();
}

/// Keeps the members of an object that have a reader, each if its reader gives a value.
/// @param value The object.
/// @param fields The members.
/// @return The object, or null if it isn't one.
json fieldsOf(const json& value, const Fields& fields) {
	if(!value.is_object()) return {};
	json kept = json::object();
	for(const auto& [key, read] : fields) {
		const auto found = value.find(key);
		if(found == value.end()) continue;
		if(json clean = read(*found); !clean.is_null()) kept[key] = std::move(clean);
	}
	return kept;
}

/// Keeps some of a list's items.
/// @param value The list.
/// @param read Gives an item's clean value, or null to leave it out.
/// @return At most Most of them, or null if there are none.
template <std::size_t Most> json someOf(const json& value, Reader read) {
	if(!value.is_array()) return {};
	json kept = json::array();
	for(const json& item : value) {
		if(kept.size() == Most) break;
		if(json clean = read(item); !clean.is_null()) kept.push_back(std::move(clean));
	}
	return kept.empty() ? json() : kept;
}

/// Keeps the bindings as written, never a value shown: an object's first members whose values are texts.
/// @param value The object.
/// @return They, or null.
json bindingsOf(const json& value) {
	if(!value.is_object()) return {};
	json kept = json::object();
	std::size_t seen = 0;
	for(const auto& [key, text] : value.items()) {
		if(seen++ == mostEach) break;
		if(text.is_string()) kept[textOf(key).get<std::string>()] = textOf(text);
	}
	return kept;
}

/// Keeps the events an element answers: the texts among a list's first items.
/// @param value The list.
/// @return They, or null.
json handlersOf(const json& value) {
	if(!value.is_array()) return {};
	json kept = json::array();
	for(std::size_t i = 0; i < std::min(value.size(), mostEach); ++i)
		if(value[i].is_string()) kept.push_back(textOf(value[i]));
	return kept;
}

/// Keeps the innermost repeats an element is inside, outermost first: each one's variable, list as written and index.
/// @param value The list.
/// @return They, or null.
json repeatOf(const json& value) {
	static const Fields fields{{"for", textOf}, {"in", textOf}, {"index", wholeOf}};
	if(!value.is_array()) return {};
	json kept = json::array();
	for(std::size_t i = value.size() - std::min(value.size(), mostRepeats); i < value.size(); ++i)
		if(value[i].is_object()) kept.push_back(fieldsOf(value[i], fields));
	return kept;
}

/// Keeps the component an element is inside: its name, whether a kit's (built in), and the node that uses it.
/// @param value The object.
/// @return It, or null.
json componentOf(const json& value) {
	static const Fields fields{{"name", textOf}, {"kit", flagOf}, {"usedAt", textOf}};
	return fieldsOf(value, fields);
}

/// Keeps where an element is written: a definition's address and kind, its file, line and column, and whether shared.
/// @param value The object.
/// @return It, or null.
json writtenAt(const json& value) {
	static const Fields fields{{"address", textOf}, {"kind", textOf},   {"file", textOf},
	                           {"line", wholeOf},   {"column", wholeOf}, {"shared", flagOf}};
	return fieldsOf(value, fields);
}

/// Gives a pick record's members but the ones only a pick of its own has.
/// @return They.
const Fields& elementFields() {
	static const Fields fields{{"node", textOf},         {"type", textOf},         {"pointer", textOf},
	                           {"bounds", numbersOf<4>}, {"bindings", bindingsOf}, {"handlers", handlersOf},
	                           {"repeat", repeatOf},     {"component", componentOf}, {"exact", flagOf},
	                           {"hitType", textOf}};
	return fields;
}

/// Tells whether a record is a drawing's.
/// @param value The record.
/// @return Whether it is.
bool isSketch(const json& value) { return textMember(value, "kind") == "sketch"; }

/// Keeps a pick record.
/// @param value The record.
/// @return It.
json pickOf(const json& value) {
	static const Fields fields = [] {
		Fields all{{"id", textOf}, {"revision", wholeOf}};
		all.insert(all.end(), elementFields().begin(), elementFields().end());
		all.emplace_back("proposal", wholeOf);
		all.emplace_back("source", writtenAt);
		return all;
	}();
	return fieldsOf(value, fields);
}

/// Keeps the roles of a list's items.
/// @param value The list.
/// @return They, or null.
json rolesOf(const json& value) { return someOf<mostRoles>(value, textOf); }

/// Keeps a drawing's part or a place's container: a pick record without its id, revision or proposal (the drawing has
/// them), and the collection it holds.
/// @param value The record.
/// @return It, or null without a `node` text.
json partOf(const json& value) {
	static const Fields fields = [] {
		Fields all = elementFields();
		all.emplace_back("source", writtenAt);
		all.emplace_back("list", textOf);
		all.emplace_back("roles", rolesOf);
		return all;
	}();
	return member(value, "node").is_string() && !isSketch(value) ? fieldsOf(value, fields) : json();
}

/// Keeps a place a mark marks: its relation to a container, where in it, and the container.
/// @param value The place.
/// @return It, or null without a `relation` text.
json placeOf(const json& value) {
	static const Fields fields{
	    {"relation", textOf},  {"axis", textOf},  {"edges", textOf}, {"before", textOf},       {"after", textOf},
	    {"child", textOf},     {"view", textOf},  {"list", textOf},  {"index", wholeOf},       {"of", wholeOf},
	    {"row", wholeOf},      {"column", wholeOf}, {"offset", numbersOf<2>}, {"size", numbersOf<2>}, {"roles", rolesOf},
	    {"container", partOf}};
	return member(value, "relation").is_string() ? fieldsOf(value, fields) : json();
}

/// Keeps an arrow's or a line's end: another mark (`{"mark": i}`), a point, a place or a part.
/// @param value The end.
/// @return It, or null if it is none of them.
json endOf(const json& value) {
	if(!value.is_object()) return {};
	if(value.contains("mark")) {
		const json& mark = value["mark"];
		const bool known = mark.is_number_integer() && mark >= 0 && mark < mostMarks;
		return known ? json{{"mark", mark}} : json();
	}
	if(value.contains("point")) {
		const json point = numbersOf<2>(value["point"]);
		return point.is_null() ? json() : json{{"point", point}};
	}
	return value.contains("relation") ? placeOf(value) : partOf(value);
}

/// Keeps one mark of a drawing: its shape, bounds, places, parts, ends and the writing it is near.
/// @param value The mark.
/// @return It, or null if its shape isn't one of markShapes.
json markOf(const json& value) {
	static const Fields fields{{"shape", textOf},
	                           {"bounds", numbersOf<4>},
	                           {"places", [](const json& places) { return someOf<mostPlaces>(places, placeOf); }},
	                           {"parts", [](const json& parts) { return someOf<mostParts>(parts, partOf); }},
	                           {"from", endOf},
	                           {"to", endOf},
	                           {"near", textOf}};
	return std::ranges::find(markShapes, textMember(value, "shape")) == markShapes.end() ? json()
	                                                                                    : fieldsOf(value, fields);
}

/// Keeps a drawing's ink, SVG path data.
/// @param value The ink.
/// @return It if it is at most inkBytes; else null (cut ink isn't ink).
json inkOf(const json& value) {
	return value.is_string() && value.get_ref<const std::string&>().size() <= inkBytes ? value : json();
}

/// Keeps a drawing's record.
/// @param value The record.
/// @param ink Whether to keep its strokes.
/// @return It.
json sketchOf(const json& value, bool ink) {
	static const Fields plainFields{{"id", textOf},
	                                {"kind", textOf},
	                                {"revision", wholeOf},
	                                {"proposal", wholeOf},
	                                {"window", numbersOf<2>},
	                                {"marks", [](const json& marks) { return someOf<mostMarks>(marks, markOf); }},
	                                {"words", flagOf}};
	json record = fieldsOf(value, plainFields);
	if(ink && value.contains("ink"))
		if(json strokes = inkOf(value["ink"]); !strokes.is_null()) record["ink"] = std::move(strokes);
	return record;
}

/// Reads the node a JSON source's text writes.
/// @param source The host's `source` record.
/// @return It, or nothing for a Lisp source, a text the host cut, or one that doesn't parse.
std::optional<json> sourceNode(const json& source) {
	const json& text = member(source, "text");
	if(textMember(source, "notation") != "json" || truthy(member(source, "cut")) || !text.is_string())
		return std::nullopt;
	try {
		return parseUntrusted(text.get_ref<const std::string&>());
	} catch(const std::exception&) {
		return std::nullopt;
	}
}

/// Finds the node at a JSON source's pointer in the document.
/// @param source The host's `source` record.
/// @param document The document, or null.
/// @return It, or nothing if there is no pointer or no node there.
std::optional<json> documentNode(const json& source, const json& document) {
	const std::string pointer = textMember(source, "pointer");
	if(!document.is_object() || !pointer.starts_with('/')) return std::nullopt;
	try {
		return *locate(document, pointer).value;
	} catch(const std::exception&) {
		return std::nullopt;
	}
}

} // namespace

json pointedAt(const json& records, std::size_t most, bool ink) {
	json kept = json::array();
	if(!records.is_array()) return kept;
	for(const json& record : records) {
		if(kept.size() == most) break;
		if(member(record, "node").is_string() && !isSketch(record)) kept.push_back(pickOf(record));
	}
	for(const json& record : records) {
		if(!isSketch(record)) continue;
		json drawing = sketchOf(record, ink);
		if(!drawing.contains("marks")) continue; // one without a mark kept says nothing
		kept.push_back(std::move(drawing));
		break;
	}
	return kept;
}

bool needsDocument(const json& source, std::optional<int> depth) {
	return depth && textMember(source, "notation") == "json" && !sourceNode(source);
}

std::string sourceReply(const json& source, const json& document, std::optional<int> depth) {
	json fields = source;
	fields.erase("text");
	std::optional<json> node = depth ? sourceNode(source) : std::nullopt;
	if(!node && needsDocument(source, depth)) {
		node = documentNode(source, document);
		if(node) fields.erase("cut"); // the node is whole
	}
	if(!node || !depth) {
		const std::string text = textMember(source, "text");
		return compact(fields) + (text.empty() ? "" : "\n" + text);
	}
	const json shown = pruned(*node, textMember(source, "node"), *depth);
	if(shown != *node) fields["depth"] = *depth;
	return compact(fields) + "\n" + compact(shown);
}

} // namespace affresco::mcp
