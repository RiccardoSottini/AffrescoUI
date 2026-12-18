/// @file
/// The effects of a change that permission rules judge: the places a pattern covers, whether a change
/// touches them, and the area an operation touches.

#include "permissions/Permissions.hpp"

#include "revisions/Deltas.hpp"

#include <algorithm>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <utility>

namespace affresco::vcs::detail {

namespace {

/// Stands in for masked-out parts: equal on both sides, whatever was there.
constexpr const char* masked = "\x01masked";

/// Splits a JSON Pointer into its (still escaped) segments.
/// @param pointer e.g. "/root/children/0".
/// @return e.g. {"root", "children", "0"}; nothing for "".
std::vector<std::string> split(std::string_view pointer) {
	std::vector<std::string> segments;
	std::size_t start = 1;
	while(start <= pointer.size() && !pointer.empty()) {
		const std::size_t slash = pointer.find('/', start);
		segments.emplace_back(
		    pointer.substr(start, slash == std::string_view::npos ? std::string_view::npos : slash - start));
		if(slash == std::string_view::npos) break;
		start = slash + 1;
	}
	return segments;
}

/// Joins the first segments into a JSON Pointer.
/// @param segments Escaped segments.
/// @param count How many.
/// @return The pointer.
std::string join(const std::vector<std::string>& segments, std::size_t count) {
	std::string pointer;
	for(std::size_t i = 0; i < count; ++i) pointer += "/" + segments[i];
	return pointer;
}

/// One place a pattern covers.
struct Place {
	std::string name;    ///< As the pattern names it: "#id/..." stays "#id/...", so moved nodes compare alike.
	std::string pointer; ///< Where it is in the view.
};

/// Adds the places one segment of a pattern leads to from a place: the segment itself, or for "*" every
/// member of an object or element of an array there (nothing if it is neither).
/// @param view The view.
/// @param place The place.
/// @param segment The segment, still escaped (split()).
/// @param next Gets the places.
void expandSegment(const json& view, const Place& place, const std::string& segment, std::vector<Place>& next) {
	if(segment != "*") {
		next.push_back({place.name + "/" + segment, place.pointer + "/" + segment});
		return;
	}
	const json* value = locate(view, place.pointer);
	if(value && value->is_object()) {
		for(const auto& [key, item] : value->items())
			next.push_back({place.name + "/" + escapeKey(key), place.pointer + "/" + escapeKey(key)});
	} else if(value && value->is_array()) {
		for(std::size_t i = 0; i < value->size(); ++i)
			next.push_back({place.name + "/" + std::to_string(i), place.pointer + "/" + std::to_string(i)});
	}
}

/// Finds the node with an id in a tree, depth first.
/// @param node The tree (its depth is bounded by the parser's).
/// @param id The id.
/// @param at The tree's JSON Pointer.
/// @return The node's JSON Pointer, or std::nullopt if the tree has none with that id.
std::optional<std::string> pathIn(const json& node, std::string_view id, const std::string& at) {
	if(!node.is_object()) return std::nullopt;
	if(const auto own = node.find("id");
	   own != node.end() && own->is_string() && own->get_ref<const std::string&>() == id)
		return at;
	if(const auto children = node.find("children"); children != node.end() && children->is_array())
		for(std::size_t i = 0; i < children->size(); ++i)
			if(auto found = pathIn((*children)[i], id, at + "/children/" + std::to_string(i))) return found;
	return std::nullopt;
}

/// The copies of a node in the view's forms: a form's tree reuses the ids of the root it replaces, and a rule on
/// "#id" covers each copy, not only the one "#id" finds first.
/// @param view The view.
/// @param id The id.
/// @param first Where "#id" leads, left out.
/// @return One place per form that has the id, named "/forms/<name>/node#id" so each copy compares with itself.
std::vector<Place> formCopies(const json& view, std::string_view id, const std::string& first) {
	std::vector<Place> copies;
	const auto forms = view.find("forms");
	if(forms == view.end() || !forms->is_object()) return copies;
	for(const auto& [name, form] : forms->items()) {
		const auto node = form.is_object() ? form.find("node") : form.end();
		if(node == form.end()) continue;
		const std::string tree = "/forms/" + escapeKey(name) + "/node";
		if(auto pointer = pathIn(*node, id, tree); pointer && *pointer != first)
			copies.push_back({tree + "#" + std::string(id), std::move(*pointer)});
	}
	return copies;
}

/// Lists the places a pattern covers in a view, expanding "*" (one segment) and "#id" (every node with that id: the
/// one "#id" finds, and its copies in the forms).
/// @param rules Finds "#id" nodes.
/// @param view The view.
/// @param pattern The pattern (empty: the whole view).
/// @return The places; none if a "#id" isn't there.
std::vector<Place> expand(const DocumentRules& rules, const json& view, const std::string& pattern) {
	std::vector<Place> places;
	std::string rest = pattern;
	if(pattern.starts_with('#')) {
		const std::size_t slash = pattern.find('/');
		const std::string id = pattern.substr(1, slash == std::string::npos ? std::string::npos : slash - 1);
		const auto node = rules.findNode(view, id);
		if(!node) return {};
		places.push_back({"#" + id, *node});
		std::ranges::move(formCopies(view, id, *node), std::back_inserter(places));
		rest = slash == std::string::npos ? "" : pattern.substr(slash);
	} else {
		places.push_back({"", ""});
	}

	for(const std::string& segment : split(rest)) {
		std::vector<Place> next;
		for(const Place& place : places) expandSegment(view, place, segment, next);
		places = std::move(next);
	}
	return places;
}

/// Masks what patterns cover out of a view: object members are removed, array elements replaced, so the
/// positions of the others don't move.
/// @param rules Finds "#id" nodes.
/// @param view The view.
/// @param patterns The patterns.
/// @return The rest of the view.
json mask(const DocumentRules& rules, json view, const std::vector<std::string>& patterns) {
	std::vector<std::string> pointers;
	for(const std::string& pattern : patterns)
		for(Place& place : expand(rules, view, pattern)) pointers.push_back(std::move(place.pointer));

	for(const std::string& pointer : pointers) {
		if(pointer.empty()) return masked;
		try {
			const json::json_pointer p(pointer);
			if(!view.contains(p)) continue; // absent, or inside something already masked
			json& parent = view[p.parent_pointer()];
			if(parent.is_object()) parent.erase(p.back());
			else view[p] = masked;
		} catch(const json::exception&) { // NOLINT(bugprone-empty-catch): a place the view can't hold masks nothing
		}
	}
	return view;
}

/// The id of the node at a pointer, if it is one "#id" would find.
/// @param rules Finds "#id" nodes.
/// @param view The view.
/// @param pointer The pointer.
/// @return The id, or std::nullopt.
std::optional<std::string> nodeIdAt(const DocumentRules& rules, const json& view, const std::string& pointer) {
	const json* value = locate(view, pointer);
	if(!value || !value->is_object() || !value->contains("id") || !(*value)["id"].is_string()) return std::nullopt;
	std::string id = (*value)["id"].get<std::string>();
	if(rules.findNode(view, id) != pointer) return std::nullopt;
	return id;
}

} // namespace

const json* locate(const json& value, const std::string& pointer) {
	try {
		const json::json_pointer p(pointer);
		return value.contains(p) ? &value.at(p) : nullptr;
	} catch(const json::exception&) {
		return nullptr;
	}
}

// Member by member, so the document's own "state" (often as large as the live one) is never copied only to be replaced
json view(const json& document, const json& state) {
	if(!document.is_object()) return view(json(document), state); // as operator[] treats it: null becomes an object
	json result = json::object();
	for(auto member = document.begin(); member != document.end(); ++member)
		result[member.key()] = member.key() == "state" ? state : *member;
	if(!document.contains("state")) result["state"] = state;
	return result;
}

json view(json&& document, const json& state) {
	document["state"] = state; // in place if it is there, else after the other sections, as the copy above does
	return std::move(document);
}

std::string channelOf(std::string_view author) { return std::string(author.substr(0, author.find('/'))); }

std::size_t countedApprovals(const std::vector<std::string>& approvals) {
	std::set<std::string> channels;
	for(const std::string& reviewer : approvals) channels.insert(channelOf(reviewer));
	return channels.size();
}

bool authorMatches(std::string_view ruleAuthor, std::string_view author) {
	return ruleAuthor == "*" || ruleAuthor == author || ruleAuthor == channelOf(author);
}

// Compared by name ("#id/..."), so a protected node that only moved (its siblings changed) is unchanged
bool changes(const DocumentRules& rules, const json& before, const json& after, const std::string& pattern) {
	const auto contents = [&](const json& view) {
		std::map<std::string, const json*> found;
		for(const Place& place : expand(rules, view, pattern)) found[place.name] = locate(view, place.pointer);
		return found;
	};
	const auto a = contents(before), b = contents(after);
	return !std::ranges::equal(a, b, [](const auto& x, const auto& y) {
		return x.first == y.first && (x.second && y.second ? *x.second == *y.second : x.second == y.second);
	});
}

bool reaches(const DocumentRules& rules, const json& before, const json& after, const std::string& pattern) {
	return changes(rules, before, after, pattern) || rules.changesCodeUnder(before, after, pattern);
}

bool onlyInside(const DocumentRules& rules, const json& before, const json& after,
                const std::vector<std::string>& patterns) {
	return mask(rules, before, patterns) == mask(rules, after, patterns);
}

std::string area(const DocumentRules& rules, const json& view, const std::string& pointer) {
	std::vector<std::string> segments = split(pointer);
	if(segments.empty()) return "/root";

	const json* container = locate(view, join(segments, segments.size() - 1));
	if(segments.back() == "-" || (container && container->is_array())) segments.pop_back();
	if(segments.empty()) return "/root";

	if(segments[0] == "root" || segments[0] == "templates" || segments[0] == "overlays") {
		for(std::size_t n = segments.size(); n > 0; --n) {
			const std::string at = join(segments, n);
			if(at == "/root") break; // the root node names everything
			if(const auto id = nodeIdAt(rules, view, at)) return "#" + *id;
		}
		if(segments[0] == "root") return "/root";
	}
	return join(segments, std::min<std::size_t>(segments[0] == "program" ? 3 : 2, segments.size()));
}

bool narrow(std::string_view area) { return area.starts_with('#') || split(area).size() >= 2; }

} // namespace affresco::vcs::detail
