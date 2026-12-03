/// @file
/// @brief Deltas between documents, exact for ordered JSON, and applying them safely.

#include "revisions/Deltas.hpp"

#include "permissions/Permissions.hpp"

#include <algorithm>
#include <bit>
#include <cstdint>

namespace affresco::vcs::detail {

using expect::fail;

namespace {

/// @brief Appends an object's key to text, escaping '~' as "~0" and '/' as "~1".
/// @param text The text.
/// @param key The key.
void appendEscaped(std::string& text, std::string_view key) {
	for(const char c : key) {
		if(c == '~') text += "~0";
		else if(c == '/') text += "~1";
		else text += c;
	}
}

/// @brief Appends an object's key to a JSON Pointer.
/// @param path The pointer.
/// @param key The key, escaped as it is appended.
void appendKey(std::string& path, std::string_view key) {
	path += '/';
	appendEscaped(path, key);
}

/// @brief Appends a list position to a JSON Pointer.
/// @param path The pointer.
/// @param position The position.
void appendPosition(std::string& path, std::size_t position) {
	path += '/';
	path += std::to_string(position);
}

/// @brief Tells whether two objects have the same keys in the same order: the usual case, compared key by key
/// without looking any key up.
/// @param from The object before.
/// @param to The object after.
/// @return true if they do.
bool sameKeys(const json& from, const json& to) {
	if(from.size() != to.size()) return false;
	for(auto a = from.begin(), b = to.begin(); a != from.end(); ++a, ++b)
		if(a.key() != b.key()) return false;
	return true;
}

/// @brief Tells whether patching an object key by key gives the target's order of keys: the keys both have, in the
/// source's order, then the keys only the target has, appended in its order.
/// @param from The object before.
/// @param to The object after.
/// @return true if key-by-key operations rebuild it exactly.
bool keepsOrder(const json& from, const json& to) {
	std::vector<std::string_view> order;
	order.reserve(to.size());
	for(const auto& [key, value] : from.items())
		if(to.contains(key)) order.push_back(key);
	for(const auto& [key, value] : to.items())
		if(!from.contains(key)) order.push_back(key);
	auto key = order.begin();
	for(auto it = to.begin(); it != to.end(); ++it, ++key)
		if(*key != it.key()) return false;
	return true;
}

void collect(const json& from, const json& to, std::string& path, json& out);

/// @brief The operations between two objects: key by key, or one replace if that would change the order of keys.
/// @param from The object before.
/// @param to The object after.
/// @param path Its pointer: keys are appended while their values are compared, and taken off after.
/// @param out Receives the operations.
void collectObject(const json& from, const json& to, std::string& path, json& out) {
	const std::size_t length = path.size();
	if(sameKeys(from, to)) {
		for(auto a = from.begin(), b = to.begin(); a != from.end(); ++a, ++b) {
			appendKey(path, a.key());
			collect(*a, *b, path, out);
			path.resize(length);
		}
		return;
	}
	if(!keepsOrder(from, to)) {
		out.push_back({{"op", "replace"}, {"path", path}, {"value", to}});
		return;
	}
	for(const auto& [key, value] : from.items()) {
		appendKey(path, key);
		if(const auto there = to.find(key); there != to.end()) collect(value, *there, path, out);
		else out.push_back({{"op", "remove"}, {"path", path}});
		path.resize(length);
	}
	for(const auto& [key, value] : to.items()) {
		if(from.contains(key)) continue;
		appendKey(path, key);
		out.push_back({{"op", "add"}, {"path", path}, {"value", value}});
		path.resize(length);
	}
}

/// @brief The operations between two lists: their common start and end stay, the items between are compared in pairs,
/// and the rest are removed or added.
/// @param from The list before.
/// @param to The list after.
/// @param path Its pointer: positions are appended while they are compared, and taken off after.
/// @param out Receives the operations.
void collectList(const json& from, const json& to, std::string& path, json& out) {
	const std::size_t n = from.size(), m = to.size(), length = path.size();
	std::size_t start = 0;
	while(start < n && start < m && identical(from[start], to[start])) ++start;
	std::size_t end = 0;
	while(end < n - start && end < m - start && identical(from[n - 1 - end], to[m - 1 - end])) ++end;

	const std::size_t removed = n - start - end, added = m - start - end, paired = std::min(removed, added);
	for(std::size_t i = 0; i < paired; ++i) {
		appendPosition(path, start + i);
		collect(from[start + i], to[start + i], path, out);
		path.resize(length);
	}
	for(std::size_t i = paired; i < removed; ++i) { // each removal moves the next one into the same place
		appendPosition(path, start + paired);
		out.push_back({{"op", "remove"}, {"path", path}});
		path.resize(length);
	}
	for(std::size_t i = paired; i < added; ++i) {
		appendPosition(path, start + i);
		out.push_back({{"op", "add"}, {"path", path}, {"value", to[start + i]}});
		path.resize(length);
	}
}

/// @brief The operations between two values.
/// @param from The value before.
/// @param to The value after.
/// @param path Its pointer.
/// @param out Receives the operations.
void collect(const json& from, const json& to, std::string& path, json& out) {
	if(from.is_object() && to.is_object()) return collectObject(from, to, path, out);
	if(from.is_array() && to.is_array()) return collectList(from, to, path, out);
	if(!identical(from, to)) out.push_back({{"op", "replace"}, {"path", path}, {"value", to}});
}

/// @brief Whether a member of an operation is text.
/// @param operation The operation.
/// @param key The member.
bool hasText(const json& operation, const char* key) { return operation.contains(key) && operation[key].is_string(); }

/// @brief Refuses to add inside a value that can't hold anything, such as a number, with an error that names it.
/// @param document The document.
/// @param path Where the operation adds.
/// @param where The operation's place, for the error.
/// @throws DocumentError If the parent is there and is neither an object, an array nor null.
void expectContainerAt(const json& document, const json::json_pointer& path, const std::string& where) {
	const json* parent = path.empty() ? nullptr : locate(document, path.parent_pointer().to_string());
	if(parent && !parent->is_structured() && !parent->is_null()) // null becomes an object, as in nlohmann::json
		fail(where, "'" + path.parent_pointer().to_string() + "' is a " + parent->type_name() +
		                ": nothing can be added inside it");
}

} // namespace

bool identical(const json& a, const json& b) {
	if(a.type() != b.type()) return a.is_number_integer() && b.is_number_integer() && a == b; // 5 and 5u write alike
	switch(a.type()) {
	case json::value_t::object:
		if(a.size() != b.size()) return false;
		for(auto x = a.begin(), y = b.begin(); x != a.end(); ++x, ++y)
			if(x.key() != y.key() || !identical(*x, *y)) return false;
		return true;
	case json::value_t::array:
		return a.size() == b.size() &&
		       std::equal(a.begin(), a.end(), b.begin(), [](const json& x, const json& y) { return identical(x, y); });
	case json::value_t::number_float: // bit for bit: 0.0 and -0.0 write differently
		return std::bit_cast<std::uint64_t>(a.get<double>()) == std::bit_cast<std::uint64_t>(b.get<double>());
	default:
		return a == b;
	}
}

bool sameContent(const json& a, const json& b) {
	if(a.is_object() && b.is_object()) {
		if(a.size() != b.size()) return false;
		for(auto member = a.begin(); member != a.end(); ++member) {
			const auto other = b.find(member.key());
			if(other == b.end() || !sameContent(*member, *other)) return false;
		}
		return true;
	}
	if(a.is_array() && b.is_array())
		return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(),
		                                          [](const json& x, const json& y) { return sameContent(x, y); });
	return a == b;
}

json delta(const json& from, const json& to) {
	json out = json::array();
	std::string path;
	collect(from, to, path, out);
	return out;
}

// collectObject() at the top, skipping the sections that can't differ: they would add no operation
json delta(const json& from, const json& to, std::span<const std::string> sections) {
	if(!from.is_object() || !to.is_object() || !sameKeys(from, to)) return delta(from, to);
	json out = json::array();
	std::string path;
	for(auto a = from.begin(), b = to.begin(); a != from.end(); ++a, ++b) {
		if(std::ranges::find(sections, a.key()) == sections.end()) continue;
		appendKey(path, a.key());
		collect(*a, *b, path, out);
		path.clear();
	}
	return out;
}

void applyOperation(json& document, json operation, const std::string& where) {
	const std::string kind = hasText(operation, "op") ? operation["op"].get<std::string>() : "";
	if(kind == "move" && hasText(operation, "path") && hasText(operation, "from")) {
		json value = document.at(json::json_pointer(operation["from"].get<std::string>()));
		document.patch_inplace(json::array({{{"op", "remove"}, {"path", operation["from"]}}}));
		operation = {{"op", "add"}, {"path", operation["path"]}, {"value", std::move(value)}};
	}
	if(hasText(operation, "path") && (kind == "add" || kind == "copy" || kind == "move"))
		expectContainerAt(document, json::json_pointer(operation["path"].get<std::string>()), where);
	document.patch_inplace(json::array({std::move(operation)}));
}

void applyDelta(json& document, const json& patch, const std::string& where) {
	if(!patch.is_array()) fail(where, "expected a list of operations");
	for(std::size_t i = 0; i < patch.size(); ++i)
		applyOperation(document, patch[i], where + "[" + std::to_string(i) + "]");
}

std::vector<std::string> segmentsOf(std::string_view pointer) {
	std::vector<std::string> segments;
	if(pointer.empty()) return segments;
	if(pointer.front() != '/') fail("pointer", "'" + std::string(pointer) + "' is not a JSON Pointer");
	std::string segment;
	for(std::size_t i = 1; i <= pointer.size(); ++i) {
		if(i == pointer.size() || pointer[i] == '/') {
			segments.push_back(std::move(segment));
			segment.clear();
		} else if(pointer[i] == '~' && i + 1 < pointer.size() && (pointer[i + 1] == '0' || pointer[i + 1] == '1')) {
			segment += pointer[++i] == '0' ? '~' : '/';
		} else {
			segment += pointer[i];
		}
	}
	return segments;
}

std::string escapeKey(std::string_view key) {
	std::string escaped;
	appendEscaped(escaped, key);
	return escaped;
}

std::string pointerOf(const std::vector<std::string>& segments) {
	std::string pointer;
	for(const std::string& segment : segments) appendKey(pointer, segment);
	return pointer;
}

} // namespace affresco::vcs::detail
