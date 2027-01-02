/// @file
/// What the person pointed at or drew, told in plain lines (PointedAt.hpp). Every text in them is the document's own,
/// kept on its line.

#include "bridge/PointedAt.hpp"
#include "bridge/Text.hpp"

#include <cmath>
#include <cstdint>
#include <string_view>

namespace affresco::mcp {

namespace {

/// Writes a record's text as part of a line: a control character or a line or paragraph separator becomes a space, so
/// an id or a file name a document wrote can't start a line of its own.
/// @param value The value.
/// @return It.
std::string shown(const json& value) {
	const std::string text = plain(value);
	std::string out;
	for(std::size_t i = 0; i < text.size(); ++i) {
		const std::string_view rest = std::string_view(text).substr(i);
		const auto byte = static_cast<unsigned char>(text[i]);
		// U+0080 to U+009F, then U+2028 and U+2029
		if(byte == 0xC2 && rest.size() > 1 && static_cast<unsigned char>(rest[1]) < 0xA0) i += 1;
		else if(rest.starts_with("\xE2\x80\xA8") || rest.starts_with("\xE2\x80\xA9")) i += 2;
		else if(byte >= 0x20 && byte != 0x7F) {
			out += text[i];
			continue;
		}
		out += ' ';
	}
	return out;
}

/// Writes an element's type and node.
/// @param record The record.
/// @return For example "label #title".
std::string elementText(const json& record) {
	return (record.contains("type") ? shown(record["type"]) : "element") + " " + shown(record["node"]);
}

/// Writes one line telling what a pick points at, and where it is written.
/// @param pick The pick.
/// @return The line.
std::string pickLine(const json& pick) {
	const json& source = member(pick, "source");
	std::string line = "Pointed at: " + elementText(pick);
	if(source.contains("line") && source.contains("address")) // a program: the definition that builds it
		line += ", built by " + shown(source["address"]) + ", line " + plain(source["line"]);
	else if(source.contains("file")) line += ", in " + shown(source["file"]); // a JSON document: the file it is in
	if(truthy(member(pick, "repeat"))) line += " (one of a repeat)";
	if(const json& component = member(pick, "component"); truthy(member(component, "kit")))
		line += " (inside the built-in component " + shown(member(component, "name")) + ", which can't be changed)";
	if(truthy(member(source, "shared"))) line += " (a shared add-on)";
	if(const json& exact = member(pick, "exact"); exact.is_boolean() && !exact.get<bool>())
		line += " (the nearest element with an address)";
	return line;
}

/// Writes a drawing's part or a place's container: its type and node, where it is written, and the list it holds.
/// @param part The part, or null for the screen.
/// @return It.
std::string partText(const json& part) {
	if(!part.is_object() || !part.contains("node")) return "the screen";
	const json& source = member(part, "source");
	std::string text = elementText(part);
	if(source.contains("address") && source.contains("line"))
		text += " (built by " + shown(source["address"]) + ", line " + plain(source["line"]) + ")";
	else if(source.contains("file")) text += " (in " + shown(source["file"]) + ")";
	if(part.contains("list")) text += " (a list of " + shown(part["list"]) + ")";
	return text;
}

/// Writes where in its container a place is.
/// @param place The place.
/// @return It, or "" for a relation it doesn't know.
std::string whereText(const json& place) {
	const std::string relation = textMember(place, "relation");
	if(relation == "between")
		return "between " + shown(member(place, "after")) + " and " + shown(member(place, "before"));
	if(relation == "start") return "at its start";
	if(relation == "end") return "at its end";
	if(relation == "beside") return "beside " + shown(member(place, "child"));
	if(relation == "cell")
		return "row " + plain(member(place, "row")) + ", column " + plain(member(place, "column")) + " (from 0)";
	return "";
}

/// Writes a place: a new place in a container and where in it, or an overlay anchored to it.
/// @param place The place.
/// @return It.
std::string placeText(const json& place) {
	const std::string container = partText(member(place, "container"));
	const std::string where = whereText(place);
	std::string text;
	if(textMember(place, "relation") == "anchor")
		text = "an overlay at the " + (place.contains("edges") ? shown(place["edges"]) : "edges") + " of " + container;
	else if(!where.empty()) text = "a new place in " + container + ", " + where;
	else text = "a place (" + shown(member(place, "relation")) + ") in " + container;
	if(place.contains("list"))
		text += "; inside the list " + shown(place["list"]) + ": a new item there is data";
	return text;
}

/// Writes a number as a whole one, a half to the even one.
/// @param value The number.
/// @return It.
std::string rounded(const json& value) {
	return std::to_string(static_cast<std::int64_t>(std::nearbyint(value.get<double>())));
}

/// Writes an arrow's or a line's end.
/// @param end The end.
/// @return It.
std::string endText(const json& end) {
	if(end.contains("mark")) return "mark " + std::to_string(end["mark"].get<std::int64_t>() + 1);
	if(end.contains("point")) return "the point " + rounded(end["point"][0]) + ", " + rounded(end["point"][1]);
	return end.contains("relation") ? placeText(end) : partText(end);
}

/// Writes what a shape drawn on the app marks: its first place and one alternative, or the parts it covers.
/// @param mark The mark.
/// @return It.
std::string coveredText(const json& mark) {
	const json& places = member(mark, "places");
	const json& parts = member(mark, "parts");
	std::string text;
	if(!places.empty()) text += " at " + placeText(places[0]);
	if(!parts.empty()) text += places.empty() ? " over " : "; it covers ";
	for(std::size_t i = 0; i < parts.size(); ++i) text += (i > 0 ? ", " : "") + partText(parts[i]);
	if(places.empty() && parts.empty()) text += " over nothing the app built";
	if(places.size() > 1) text += " (or " + placeText(places[1]) + ")";
	return text;
}

/// Writes one line telling what a mark of a drawing marks.
/// @param mark The mark.
/// @param number Its number, from 1.
/// @return The line.
std::string markLine(const json& mark, std::size_t number) {
	const std::string shape = textMember(mark, "shape");
	std::string line = "Drew " + std::to_string(number) + ": " + (shape == "ink" ? "writing" : shape);
	if((shape == "arrow" || shape == "line") && (mark.contains("from") || mark.contains("to"))) {
		for(const char* key : {"from", "to"})
			if(mark.contains(key)) line += " " + std::string(key) + " " + endText(mark[key]);
		return line;
	}
	if(shape == "ink")
		return line + (mark.contains("near") ? " near " + shown(mark["near"]) : "") +
		       ", not read (the words are the request's)";
	line += coveredText(mark);
	if(shape == "cross") line += ": the person asks to remove what it crosses";
	if(shape == "tick") line += ": the person asks to keep what it ticks as it is";
	return line;
}

} // namespace

std::vector<std::string> pickLines(const json& records) {
	std::vector<std::string> lines;
	for(const json& record : records) {
		if(textMember(record, "kind") != "sketch") {
			lines.push_back(pickLine(record));
			continue;
		}
		std::size_t number = 0;
		for(const json& mark : member(record, "marks")) lines.push_back(markLine(mark, ++number));
	}
	return lines;
}

} // namespace affresco::mcp
