/// @file
/// The lens layer's nodes (LensNodes.hpp).

#include "LensNodes.hpp"

#include "Library.hpp"

#include <algorithm>
#include <array>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

/// The keys a replacement keeps from the node it replaces: its id and where it is placed. Its sizes and position are
/// each item's, not the collection's, so they go, as does a place that reads the repeat's item or index.
constexpr auto keptKeys = std::to_array<std::string_view>(
    {"id", "slot", "cell", "anchors", "fill", "grow", "shrink", "alignSelf", "justifySelf"});

/// The most columns a grid has: a span of them all, which a grid clamps to its own.
constexpr int maxGridColumns = 1000;

/// The keys that say how much room a node takes in its parent.
constexpr auto roomKeys = std::to_array<std::string_view>({"anchors", "fill", "grow"});

/// The names only the layer writes.
constexpr auto reservedNames = std::to_array<std::string_view>({lensItemsName, lensSetName, lensOfKey, lensItemKey});

/// What every reserved name starts with: each is found by the letter after it.
constexpr std::string_view sharedStart = "lens";
static_assert(std::ranges::all_of(reservedNames, [](std::string_view name) { return name.starts_with(sharedStart); }));

/// How long the shortest reserved name is: a shorter text holds none.
constexpr std::size_t shortest = std::ranges::min(reservedNames, {}, &std::string_view::size).size();

/// The letters after "lens" in the reserved names, each once: a text is searched once for each of them, not once for
/// each name ("lensItems" and "lensItem" share 'I').
constexpr std::string_view capitals = "ISO";
static_assert(std::ranges::all_of(reservedNames,
                                  [](std::string_view name) { return capitals.contains(name[sharedStart.size()]); }));
static_assert(std::ranges::all_of(capitals, [](char capital) {
	return std::ranges::any_of(reservedNames,
	                           [capital](std::string_view name) { return name[sharedStart.size()] == capital; }) &&
	       capitals.find(capital) == capitals.rfind(capital);
}));

/// Which characters are one of the capitals, by the character's byte.
constexpr std::array<bool, 256> isCapital = [] {
	std::array<bool, 256> table{};
	for(const char capital : capitals) table[static_cast<unsigned char>(capital)] = true;
	return table;
}();

/// How long a text is read a character at a time: a longer one, such as a program's source, is searched for each
/// capital at memchr's pace, a shorter one in one pass that costs less than a search for each.
constexpr std::size_t shortText = 16;

/// Whether a character can be part of a name, so a reserved name inside a longer one isn't that name.
/// @param c The character.
/// @return true for a letter, a digit or '_'.
[[nodiscard]] bool isNameCharacter(char c) noexcept {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

/// The first of the reserved names listed before a limit that a text holds as a word, with its capital at a place.
/// @param text The text.
/// @param found The capital's place: at least the length of "lens", and inside the text.
/// @param before The limit: only the names listed before it are tried.
/// @return The name's index in the list, or `before` if none of them is there.
[[nodiscard]] std::size_t reservedAt(std::string_view text, std::size_t found, std::size_t before) noexcept {
	const std::size_t at = found - sharedStart.size();
	std::string_view rest = text;
	rest.remove_prefix(at); // at < found < text.size()
	// Most capitals aren't after a word's "lens", and are left at once: only then are the names tried
	if(!rest.starts_with(sharedStart) || (at != 0 && isNameCharacter(text[at - 1]))) return before;
	rest.remove_prefix(sharedStart.size());
	for(std::size_t index = 0; index < before; ++index) {
		std::string_view name = reservedNames[index];
		name.remove_prefix(sharedStart.size());
		if(rest.starts_with(name) && (name.size() == rest.size() || !isNameCharacter(rest[name.size()]))) return index;
	}
	return before;
}

/// The reserved name a text holds as a word: the first in the list of those it holds, wherever each is.
/// @param text The text.
/// @return The name, or empty if it holds none.
[[nodiscard]] std::string_view reservedIn(std::string_view text) noexcept {
	if(text.size() < shortest) return {};
	// Searched by the capital after "lens" ('I', 'S', 'O'), rare in a document and rarer in a program: a document's
	// every text, a program's whole source among them, is read on each revision. Each place found is tried against the
	// names not yet beaten, so the text is read once for each capital, not each name, or once in all when it is short
	std::size_t first = reservedNames.size();
	if(text.size() <= shortText) {
		for(std::size_t found = sharedStart.size(); found < text.size() && first != 0; ++found)
			if(isCapital[static_cast<unsigned char>(text[found])]) first = reservedAt(text, found, first);
	} else {
		for(const char capital : capitals)
			for(std::size_t found = text.find(capital, sharedStart.size());
			    found != std::string_view::npos && first != 0; found = text.find(capital, found + 1U))
				first = reservedAt(text, found, first);
	}
	return first == reservedNames.size() ? std::string_view() : reservedNames[first];
}

/// Tells whether a value names a reserved name anywhere, in a text or a key, without building any place.
/// @param document The value.
/// @return true if it does.
[[nodiscard]] bool namesReserved(const json& document) {
	std::vector<const json*> pending;
	pending.reserve(256); // one allocation for most documents, not one each time the walk grows
	pending.push_back(&document);
	while(!pending.empty()) {
		const json* value = pending.back();
		pending.pop_back();
		if(value->is_string()) {
			if(!reservedIn(value->get_ref<const std::string&>()).empty()) return true;
		} else if(value->is_object()) {
			for(const auto& [key, item] : value->items()) {
				if(!reservedIn(key).empty()) return true;
				pending.push_back(&item);
			}
		} else if(value->is_array()) {
			for(const json& item : *value) pending.push_back(&item);
		}
	}
	return false;
}

/// The problem a reserved name found at a place is.
/// @param place The place.
/// @param name The name.
/// @return It.
[[nodiscard]] LensNameProblem reserved(std::string place, std::string_view name) {
	return {std::move(place),
	        "'" + std::string(name) + "' belongs to the lens layer, a person's own view: a document can't write it"};
}

/// A place one step further in.
/// @param place The place so far ("" for the document).
/// @param key The key.
/// @return "place.key", or "key".
[[nodiscard]] std::string placeOfKey(const std::string& place, const std::string& key) {
	return place.empty() ? key : place + "." + key;
}

/// Whether a text holds a name as a word.
/// @param text The text.
/// @param name The name.
/// @return true if it does.
[[nodiscard]] bool holdsWord(std::string_view text, std::string_view name) noexcept {
	for(std::size_t at = text.find(name); at != std::string_view::npos; at = text.find(name, at + 1U)) {
		const std::size_t end = at + name.size();
		if((at == 0 || !isNameCharacter(text[at - 1])) && (end == text.size() || !isNameCharacter(text[end])))
			return true;
	}
	return false;
}

/// Whether a value a node writes reads its repeat's item or index: then it is each item's, not the collection's.
/// A literal text that only spells one of them counts too: dropping it costs the lens the room the node asked for,
/// never an error.
/// @param value The value, as written (a template, an operator's arguments, or a literal).
/// @param repeat The node's "repeat".
/// @return true if a text in it holds the item's or the index's name as a word.
[[nodiscard]] bool readsItem(const json& value, const json& repeat) {
	const json item = repeat.is_object() ? repeat.value("for", json("item")) : json("item");
	const json index = repeat.is_object() ? repeat.value("index", json("index")) : json("index");
	std::vector<const json*> pending{&value};
	while(!pending.empty()) {
		const json* at = pending.back();
		pending.pop_back();
		if(at->is_string()) {
			const std::string& text = at->get_ref<const std::string&>();
			if((item.is_string() && holdsWord(text, item.get_ref<const std::string&>())) ||
			   (index.is_string() && holdsWord(text, index.get_ref<const std::string&>())))
				return true;
		} else if(at->is_structured()) {
			for(const json& inner : *at) pending.push_back(&inner);
		}
	}
	return false;
}

/// Gives a replacement the room the items left, unless it says how much room it takes: it grows in a row, a column or
/// a stack (unless it grows already), takes every column and the whole height of a grid, else it fills.
/// @param replacement The replacement, with the keys it kept from the node it replaces.
/// @param parentType The type of the node that holds it.
void takeRoom(json& replacement, std::string_view parentType) {
	const auto holds = [&](std::string_view key) { return replacement.contains(key); };
	if(parentType == "row" || parentType == "column" || parentType == "stack") {
		if(holds("grow")) return; // anchors and fill place a child across only: along, the parent does
		replacement["grow"] = 1;
		if(!holds("alignSelf") && !holds("anchors") && !holds("fill")) replacement["alignSelf"] = "stretch";
		return;
	}
	if(std::ranges::any_of(roomKeys, holds)) return;
	if(parentType == "grid") { // one item's cell would hold the whole lens: it takes every column instead
		if(!replacement.contains("cell"))
			replacement["cell"] = {{"column", 1}, {"row", 1}, {"columnSpan", maxGridColumns}};
		replacement["height"] = "100%";
	} else {
		replacement["fill"] = true;
	}
}

/// The tokens of a JSON Pointer: "/root/children/0" gives "root", "children" and "0".
/// @param address The pointer, starting with '/'.
/// @return Its tokens, as written (no "~" escapes undone).
std::vector<std::string_view> tokensOf(std::string_view address) {
	std::vector<std::string_view> tokens;
	for(std::size_t at = 1; at <= address.size();) {
		const std::size_t end = std::min(address.find('/', at), address.size());
		tokens.push_back(address.substr(at, end - at));
		at = end + 1;
	}
	return tokens;
}

/// Tells whether a token is an index: one or more digits.
/// @param token The token.
/// @return Whether it is.
bool isIndex(std::string_view token) {
	return !token.empty() && std::ranges::all_of(token, [](char c) { return c >= '0' && c <= '9'; });
}

/// Tells whether an address is a node of the document's own trees: the root, or a screen or an overlay, then its
/// children ("/root/children/0/children/2"), never a place in the state, the data or the components. It holds
/// nothing that would end the quoted text lensUse() writes it in.
/// @param address A JSON Pointer.
/// @return Whether it is.
bool isNodeAddress(std::string_view address) {
	if(address.empty() || address.front() != '/' || address.find_first_of("'\\{}") != std::string_view::npos)
		return false;
	const std::vector<std::string_view> tokens = tokensOf(address);
	std::size_t at = tokens[0] == "root" ? 1 : (tokens[0] == "screens" || tokens[0] == "overlays") ? 2 : 0;
	if(at == 0 || tokens.size() < at || (tokens.size() - at) % 2 != 0) return false;
	for(; at < tokens.size(); at += 2)
		if(tokens[at] != "children" || !isIndex(tokens[at + 1])) return false;
	return true;
}

} // namespace

json* lensTarget(json& document, std::string_view address) {
	if(!isNodeAddress(address)) return nullptr;
	try {
		const json::json_pointer pointer{std::string(address)};
		if(!document.contains(pointer)) return nullptr;
		json& node = document.at(pointer);
		if(!node.is_object() || !node.contains("repeat")) return nullptr;
		// One inside another's rows is shown once per row, and each would be changed as the last: the outer one is
		// what a lens shows, grouped
		for(json::json_pointer outer = pointer.parent_pointer(); !outer.empty(); outer = outer.parent_pointer())
			if(const json& around = document.at(outer); around.is_object() && around.contains("repeat")) return nullptr;
		return &node;
	} catch(const json::exception&) {
		return nullptr; // not a pointer, or one through a value that has no such key
	}
}

const json* lensTarget(const json& document, std::string_view address) {
	// NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): it only reads
	return lensTarget(const_cast<json&>(document), address);
}

json lensUse(std::string_view address, std::string_view lens, const json& mapping, bool dated) {
	// Written into an expression: an address that could end its quoted text (or be no node's) is none of the layer's
	if(!isNodeAddress(address)) return nullptr;
	const std::string quoted = "'" + std::string(address) + "'"; // LensLayer takes addresses without quotes
	json with = {{"items", "{{" + std::string(lensItemsName) + "(" + quoted + ")}}"},
	             {"map", mapping},
	             {"group", "{{" + std::string(lensItemsName) + "(" + quoted + ", 'group')}}"},
	             {"onSet", lensSetName}};
	if(dated) with["today"] = "{{state.today}}";
	return {{"use", lens}, {"with", std::move(with)}, {lensOfKey, address}};
}

json lensUseAt(const json& use, std::string_view address) {
	const json& with = use.at("with");
	return lensUse(address, use.at("use").get_ref<const std::string&>(), with.value("map", json::object()),
	               with.contains("today"));
}

json collectionIdentity(const json& node) {
	if(const auto id = node.find("id"); id != node.end() && id->is_string()) return {{"id", *id}};
	return {{"repeat", node.value("repeat", json())}};
}

bool isCollection(const json* node, const json& identity) {
	return node != nullptr && collectionIdentity(*node) == identity;
}

std::string findCollection(const json& document, const json& identity) {
	const auto id = identity.find("id");
	if(id == identity.end()) return {};
	// Depth first with a stack of its own: a document's depth is capped when it is read, never by this
	std::vector<std::pair<const json*, json::json_pointer>> pending{{&document, json::json_pointer()}};
	while(!pending.empty()) {
		auto [node, at] = std::move(pending.back());
		pending.pop_back();
		if(node->is_object() && node->contains("repeat") && node->value("id", json()) == *id) return at.to_string();
		if(node->is_object())
			for(const auto& [key, value] : node->items())
				if(value.is_structured()) pending.emplace_back(&value, at / key);
		if(node->is_array())
			for(std::size_t i = 0; i < node->size(); ++i)
				if((*node)[i].is_structured()) pending.emplace_back(&(*node)[i], at / i);
	}
	return {};
}

json lensReplacement(const json& node, const json& use, std::string_view parentType) {
	json replacement = use;
	const json noRepeat = json::object();
	const json& repeat = node.contains("repeat") ? node["repeat"] : noRepeat;
	for(const std::string_view key : keptKeys) // a place that reads the item is each item's: it goes with the sizes
		if(const auto found = node.find(key); found != node.end() && (key == "id" || !readsItem(*found, repeat)))
			replacement[std::string(key)] = *found;
	takeRoom(replacement, parentType);
	return replacement;
}

std::string lensBuiltPath(std::string_view address) {
	std::string path;
	std::size_t at = address.starts_with('/') ? 1U : 0U;
	while(at <= address.size()) {
		const std::size_t end = std::min(address.find('/', at), address.size());
		const std::string_view token = address.substr(at, end - at);
		const bool number = !token.empty() && token.find_first_not_of("0123456789") == std::string_view::npos;
		if(number && !path.empty()) path.append("[").append(token).append("]");
		else path.append(path.empty() ? "" : ".").append(token);
		at = end + 1U;
	}
	return path;
}

namespace {

/// Finds a component of a document named like one of the kit's lenses. A document's own component wins over the
/// library's, so it would be shown, and could write, as the lens a person chose.
/// @param document The document.
/// @return The problem, or nothing.
std::optional<LensNameProblem> definesKitLens(const json& document) {
	const auto components = document.is_object() ? document.find("components") : document.end();
	if(components == document.end() || !components->is_object()) return std::nullopt;
	for(const auto& [name, component] : components->items())
		if(name.starts_with("lens.") && libraryComponent(name))
			return LensNameProblem{"components." + name,
			                       "'" + name + "' is the kit's lens, a person's own view: a document can't define it"};
	return std::nullopt;
}

} // namespace

// Every text and key is read once: a revision's validation pays one scan of its text, as its size check does
std::optional<LensNameProblem> lensNameProblem(const json& document) {
	if(std::optional<LensNameProblem> kit = definesKitLens(document)) return kit;
	if(!namesReserved(document)) return std::nullopt; // the common case: one walk, no place built
	std::vector<std::pair<const json*, std::string>> pending{{&document, std::string()}};
	while(!pending.empty()) {
		auto [value, place] = std::move(pending.back());
		pending.pop_back();
		if(value->is_string()) {
			if(const std::string_view name = reservedIn(value->get_ref<const std::string&>()); !name.empty())
				return reserved(std::move(place), name);
		} else if(value->is_object()) {
			for(const auto& [key, item] : value->items()) {
				if(const std::string_view name = reservedIn(key); !name.empty())
					return reserved(placeOfKey(place, key), name);
				pending.emplace_back(&item, placeOfKey(place, key));
			}
		} else if(value->is_array()) {
			for(std::size_t i = 0; i < value->size(); ++i)
				pending.emplace_back(&(*value)[i], place + "[" + std::to_string(i) + "]");
		}
	}
	return std::nullopt;
}

} // namespace affresco::format
