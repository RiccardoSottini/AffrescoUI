/// @file
/// The records of drawings: their ink, and where a change landed against what they named.

#include "SketchRecords.hpp"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace affresco::format {

namespace {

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

json withoutInk(json record) {
	if(record.is_object()) record.erase("ink");
	return record;
}

bool isSketch(const json& record) { return record.is_object() && record.value("kind", json()) == "sketch"; }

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

} // namespace affresco::format
