/// @file
/// format::describeWire() and jsonEdits() (Wires.hpp): what the revision of a wire writes, in a JSON document's terms
/// and in a program's. The parts are read from the document as built; the state name it may add is made from the
/// input's id, so it is bounded, unique among the document's states and never a path.

#include "StatePaths.hpp"

#include "affresco/format/Wires.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <optional>

namespace affresco::format {

bool wires::plainStatePath(std::string_view path) {
	constexpr std::string_view prefix = "state.";
	if(!path.starts_with(prefix) || path.size() == prefix.size() || path.back() == '.') return false;
	bool afterDot = true;
	for(const char c : path.substr(prefix.size())) {
		if(c == '.') {
			if(afterDot) return false;
			afterDot = true;
			continue;
		}
		if(std::isalnum(static_cast<unsigned char>(c)) == 0 && c != '_') return false;
		afterDot = false;
	}
	return true;
}

std::string_view wires::filteredPath(std::string_view filter) {
	constexpr std::string_view open = "{{", close = "}}";
	if(!filter.starts_with(open) || !filter.ends_with(close) || filter.size() < open.size() + close.size()) return {};
	std::string_view inner = filter.substr(open.size(), filter.size() - open.size() - close.size());
	while(!inner.empty() && inner.front() == ' ') inner.remove_prefix(1);
	while(!inner.empty() && inner.back() == ' ') inner.remove_suffix(1);
	return plainStatePath(inner) ? inner : std::string_view{};
}

namespace {

/// The deepest a node is looked for by id; deeper nesting is no part a person points at.
constexpr int maxSearchDepth = 256;
/// The longest address a message quotes, in bytes; a longer one is cut.
constexpr std::size_t maxQuotedAddress = 64;
/// The most numbered names tried for a new state before giving up.
constexpr int maxStateNumber = 999;
/// The document's sections that hold values, not nodes: an id inside them names no part.
constexpr std::array<std::string_view, 5> valueSections{"state", "program", "data", "computed", "models"};

/// Finds the node with an id, depth first.
/// @param node Where to look, and below.
/// @param id The id.
/// @param depth How deep the search is.
/// @return It, or nullptr if none is there.
const json* nodeWithId(const json& node, std::string_view id, int depth) {
	if(depth > maxSearchDepth || !node.is_structured()) return nullptr;
	if(node.is_object()) {
		if(const auto own = node.find("id");
		   own != node.end() && own->is_string() && own->get_ref<const std::string&>() == id)
			return &node;
	}
	for(const auto& [key, child] : node.items()) {
		if(depth == 0 && std::ranges::find(valueSections, key) != valueSections.end()) continue;
		if(const json* found = nodeWithId(child, id, depth + 1)) return found;
	}
	return nullptr;
}

/// The node at an address.
/// @param document The document.
/// @param address "#id" or a JSON Pointer.
/// @return It, or nullptr if no object is there.
const json* nodeAt(const json& document, std::string_view address) {
	if(address.size() > 1 && address.front() == '#') return nodeWithId(document, address.substr(1), 0);
	if(address.empty() || address.front() != '/') return nullptr;
	try {
		const json::json_pointer pointer{std::string(address)};
		if(!document.contains(pointer)) return nullptr;
		const json& found = document.at(pointer);
		return found.is_object() ? &found : nullptr;
	} catch(const json::exception&) {
		return nullptr; // a malformed pointer points at nothing
	}
}

/// A name for a new state, from an input's id: its letters and digits, a word joined in camel case at each other
/// character, starting with a lower-case letter, at most maxWireStateName bytes with room for a number.
/// @param id The input's id; empty for none.
/// @return The name; "text" when the id gives none.
std::string stateBase(std::string_view id) {
	std::string name;
	bool upper = false;
	for(const char c : id) {
		if(name.size() + 4 >= maxWireStateName) break;
		const auto byte = static_cast<unsigned char>(c);
		if(std::isalnum(byte) == 0 || byte >= 0x80) {
			upper = !name.empty();
			continue;
		}
		if(name.empty() && std::isdigit(byte) != 0) continue; // a name starts with a letter
		name += static_cast<char>(name.empty() ? std::tolower(byte) : upper ? std::toupper(byte) : byte);
		upper = false;
	}
	return name.empty() ? "text" : name;
}

/// A name no state has, of the document or live: the base, else the base numbered from 2.
/// @param document The document.
/// @param liveState The live state; null for none.
/// @param base The name wanted (stateBase()).
/// @return It, or std::nullopt if every number up to maxStateNumber is taken.
std::optional<std::string> uniqueState(const json& document, const json& liveState, const std::string& base) {
	const auto state = document.find("state");
	const auto taken = [&](const std::string& name) {
		return (state != document.end() && state->is_object() && state->contains(name)) ||
		       (liveState.is_object() && liveState.contains(name));
	};
	if(!taken(base)) return base;
	for(int number = 2; number <= maxStateNumber; ++number)
		if(std::string numbered = base + std::to_string(number); !taken(numbered)) return numbered;
	return std::nullopt;
}

/// An address as a message quotes it: cut at maxQuotedAddress bytes.
/// @param address The address.
/// @return It, or its start and "...".
std::string quoted(std::string_view address) {
	return address.size() <= maxQuotedAddress ? std::string(address)
	                                          : std::string(address.substr(0, maxQuotedAddress)) + "...";
}

/// The revision of a "filter" wire, once both parts are found.
/// @param document The document.
/// @param liveState The live state; null for none.
/// @param input The input's node.
/// @param from The input's address.
/// @param to The list's address.
/// @return The revision, or why there is none.
std::variant<WireRevision, std::string> filterRevision(const json& document, const json& liveState, const json& input,
                                                       std::string_view from, std::string_view to) {
	WireRevision revision;
	std::string path;
	if(const auto bind = input.find("bind"); bind != input.end()) {
		if(!bind->is_string() || !wires::plainStatePath(bind->get_ref<const std::string&>()))
			return std::string("The input writes something a filter can't read: only a state, like state.search.");
		path = bind->get<std::string>();
	} else {
		const auto id = input.find("id");
		const std::optional<std::string> name = uniqueState(
		    document, liveState, stateBase(id != input.end() && id->is_string() ? id->get<std::string>() : ""));
		if(!name) return std::string("Every name for the input's new state is taken.");
		revision.state = *name;
		revision.stateForm = "(defstate " + *name + " \"\")";
		path = "state." + *name;
		revision.keys.push_back({.address = std::string(from), .key = "bind", .value = path, .form = path});
	}
	revision.keys.push_back(
	    {.address = std::string(to), .key = "filter", .value = "{{" + path + "}}", .form = "~" + path});
	revision.message = "Sculpt: wired " + quoted(from) + " to " + quoted(to) + " (filter)";
	return revision;
}

} // namespace

std::variant<WireRevision, std::string> describeWire(const json& document, std::string_view from, std::string_view to,
                                                     std::string_view behaviour, const json& liveState) {
	if(behaviour != "filter") return std::string("A wire can't do that: only filter is known.");
	if(from == to) return std::string("A wire joins two different parts.");
	const json* input = nodeAt(document, from);
	if(!input) return "No part is at " + quoted(from) + ".";
	if(!nodeAt(document, to)) return "No part is at " + quoted(to) + ".";
	return filterRevision(document, liveState, *input, from, to);
}

json jsonEdits(const WireRevision& revision) {
	json set = json::object();
	if(!revision.state.empty()) set["/state/" + revision.state] = "";
	for(const WireKey& key : revision.keys) set[key.address + "/" + key.key] = key.value;
	return {{"message", revision.message}, {"set", std::move(set)}};
}

} // namespace affresco::format
