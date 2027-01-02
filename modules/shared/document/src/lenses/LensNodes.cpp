/// @file
/// The lens layer's nodes (LensNodes.hpp).

#include "LensNodes.hpp"

#include "Library.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <exception>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

/// The keys a replacement keeps from the node it replaces: its id and where it is placed. Its sizes and position are
/// each item's, not the collection's, so they go, as does a place that reads the repeat's item or index, or an id
/// computed from them (each row's, which the lens has none of).
constexpr auto keptKeys = std::to_array<std::string_view>(
    {"id", "slot", "cell", "anchors", "fill", "grow", "shrink", "alignSelf", "justifySelf"});

/// The most columns a grid has: the span of a lens over a grid whose `columns` it can't read.
constexpr int maxGridColumns = 1000;
/// The height under which a lens leaves its header out: its items need the room.
constexpr double shortRoom = 120.0;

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

/// Whether a lens's room is written to be under shortRoom pixels high: a lens fills the node that holds it
/// (takeRoom()), so that node's `height` says.
/// @param parent The node that holds the lens, or null for none.
/// @return true if it is.
bool isShortRoom(const json& parent) {
	const auto height = parent.is_object() ? parent.find("height") : parent.end();
	return parent.is_object() && height != parent.end() && height->is_number() && height->get<double>() < shortRoom;
}

/// How many columns a grid has, as its `columns` says: a number (or an expression giving one), or a list of tracks.
/// @param grid The grid node.
/// @return The number, or the expression as written.
json gridColumns(const json& grid) {
	const auto columns = grid.find("columns");
	if(columns == grid.end()) return 2;
	if(columns->is_array()) return columns->size();
	if(columns->is_number_integer() || columns->is_string()) return *columns;
	return maxGridColumns;
}

/// Gives a replacement the room the items left, unless it says how much room it takes: it grows in a row, a column or
/// a stack (unless it grows already), takes every column and the whole height of a grid, else it fills.
/// @param replacement The replacement, with the keys it kept from the node it replaces.
/// @param parent The node that holds it (null for none).
void takeRoom(json& replacement, const json& parent) {
	const std::string parentType = parent.is_object() ? parent.value("type", "") : "";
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
			replacement["cell"] = {{"column", 1}, {"row", 1}, {"columnSpan", gridColumns(parent)}};
		replacement["width"] = "100%"; // auto tracks would be as wide as the lens: it has no width of its own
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

/// Tells whether a node lies inside a repeat's rows: one there is shown once per row, and each would be changed as the
/// last, so the outer one is what a lens shows, grouped.
/// @param document The document.
/// @param address A JSON Pointer to the node.
/// @return true if a node around it repeats, or the address is no pointer into the document.
bool inRepeatRows(const json& document, std::string_view address) {
	try {
		for(json::json_pointer outer = json::json_pointer{std::string(address)}.parent_pointer(); !outer.empty();
		    outer = outer.parent_pointer())
			if(const json& around = document.at(outer); around.is_object() && around.contains("repeat")) return true;
		return false;
	} catch(const json::exception&) {
		return true; // not a pointer, or one through a value that has no such key
	}
}

/// How deep writtenKind() reads a node's children: a deeper part is told by its depth alone.
constexpr std::size_t kindDepth = 8;

/// The keys writtenKind() leaves out: each node's own, not its kind.
constexpr auto ownKeys = std::to_array<std::string_view>({"id", "note", "when", "children"});

/// Adds a node's kind to a text (writtenKind()).
/// @param node The node, as written.
/// @param depth How deep it lies below the node whose kind is told.
/// @param kind Gets it.
void addKind(const json& node, std::size_t depth, std::string& kind) {
	if(!node.is_object()) {
		kind += node.is_string() ? "\"\"" : node.dump(); // a child written as a text
		return;
	}
	if(const auto use = node.find("use"); use != node.end() && use->is_string()) {
		kind += "use " + use->get<std::string>();
		return;
	}
	if(node.contains("repeat")) {
		kind += "repeat";
		return;
	}
	kind += node.value("type", json("panel")).dump();
	std::vector<std::string_view> keys;
	for(const auto& [key, value] : node.items())
		if(std::ranges::find(ownKeys, key) == ownKeys.end()) keys.emplace_back(key);
	std::ranges::sort(keys);
	kind += '(';
	for(const std::string_view key : keys) kind.append(key).append(",");
	kind += ')';
	const auto children = node.find("children");
	if(children == node.end() || !children->is_array()) return;
	kind += '[';
	if(depth < kindDepth)
		for(const json& child : *children) {
			addKind(child, depth + 1U, kind);
			kind += ',';
		}
	kind += ']';
}

} // namespace

std::string writtenKind(const json& node) {
	if(!node.is_object() || node.contains("repeat") || node.contains("slot") || isListed(node)) return {};
	std::string kind;
	addKind(node, 0, kind);
	return kind;
}

bool isListed(const json& node) {
	if(!node.is_object() || node.contains("repeat") || !node.contains("items")) return false;
	const json type = node.value("type", json());
	return type == "list" || type == "table" || type == "tree";
}

namespace {

/// What tells nodes of one kind (writtenKind()) at a glance, before their kinds are read whole: the component a node
/// uses, else its type, how many keys it has (but its own: ownKeys) and how many children.
/// @param node The node, as written.
/// @return The same text for any two nodes of one kind, or empty for a node that is none.
std::string glanceKind(const json& node) {
	if(!node.is_object() || node.contains("repeat") || node.contains("slot") || isListed(node)) return {};
	if(const auto use = node.find("use"); use != node.end() && use->is_string())
		return "use " + use->get<std::string>();
	const auto type = node.find("type");
	const auto children = node.find("children");
	std::string glance = type == node.end() ? std::string("panel") : type->dump();
	const auto kindKeys = std::ranges::count_if(
	    node.items(), [](const auto& item) { return std::ranges::find(ownKeys, item.key()) == ownKeys.end(); });
	glance.append(" ").append(std::to_string(kindKeys));
	glance.append(" ").append(children != node.end() && children->is_array() ? std::to_string(children->size()) : "-");
	return glance;
}

/// Adds the runs of siblings of one kind among some children (writtenRuns()).
/// @param children The children.
/// @param first The first one to read.
/// @param last One past the last.
/// @param runs Gets them.
void addRuns(const json& children, std::size_t first, std::size_t last, std::vector<WrittenRun>& runs) {
	std::string previous;
	WrittenRun run;
	const auto end = [&] {
		if(run.count >= fewestWritten) runs.push_back(run);
	};
	for(std::size_t i = first; i < last; ++i) {
		std::string kind = writtenKind(children[i]);
		if(kind.empty() || kind != previous) {
			end();
			run = WrittenRun{i, kind.empty() ? 0U : 1U};
		} else {
			++run.count;
		}
		previous = std::move(kind);
	}
	end();
}

} // namespace

std::vector<WrittenRun> writtenRuns(const json& children) {
	std::vector<WrittenRun> runs;
	if(!children.is_array() || children.size() < fewestWritten) return runs;
	// Their kinds are read whole only where enough siblings in a row look alike: most children don't
	std::vector<std::string> glances;
	glances.reserve(children.size());
	for(const json& child : children) glances.push_back(glanceKind(child));
	for(std::size_t i = 0; i < glances.size();) {
		std::size_t last = i + 1U;
		while(!glances[i].empty() && last < glances.size() && glances[last] == glances[i]) ++last;
		if(last - i >= fewestWritten) addRuns(children, i, last, runs);
		i = last;
	}
	return runs;
}

std::size_t writtenCount(const json& document, std::string_view address) {
	if(!isNodeAddress(address)) return 0;
	try {
		const json::json_pointer pointer{std::string(address)};
		const json::json_pointer list = pointer.parent_pointer();
		if(list.empty() || !isIndex(pointer.back()) || !document.contains(list)) return 0;
		const std::size_t index = std::stoul(pointer.back());
		for(const WrittenRun& run : writtenRuns(document.at(list)))
			if(run.first == index) return run.count;
	} catch(const std::exception&) {
		return 0; // not a pointer, or one through a value that has no such key
	}
	return 0;
}

json* lensTarget(json& document, std::string_view address) {
	if(!isNodeAddress(address)) return nullptr;
	try {
		const json::json_pointer pointer{std::string(address)};
		if(!document.contains(pointer)) return nullptr;
		json& node = document.at(pointer);
		if(!node.is_object() || (!node.contains("repeat") && !isListed(node) && writtenCount(document, address) == 0))
			return nullptr;
		return inRepeatRows(document, address) ? nullptr : &node;
	} catch(const json::exception&) {
		return nullptr; // not a pointer, or one through a value that has no such key
	}
}

bool takesLens(const json& document, std::string_view address) {
	return isNodeAddress(address) && !inRepeatRows(document, address);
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
		if(node->is_object() && node->value("id", json()) == *id && lensTarget(document, at.to_string()))
			return at.to_string();
		if(node->is_object())
			for(const auto& [key, value] : node->items())
				if(value.is_structured()) pending.emplace_back(&value, at / key);
		if(node->is_array())
			for(std::size_t i = 0; i < node->size(); ++i)
				if((*node)[i].is_structured()) pending.emplace_back(&(*node)[i], at / i);
	}
	return {};
}

namespace {

/// Takes the ids out of a node and the nodes inside it, so a copy of it builds no part another has.
/// @param node The node, changed.
void dropIds(json& node) {
	if(!node.is_object()) return;
	node.erase("id");
	if(const auto children = node.find("children"); children != node.end() && children->is_array())
		for(json& child : *children) dropIds(child);
}

} // namespace

std::string rowViewImage(std::string_view address, std::size_t index) {
	std::array<char, 17> hex{};
	const unsigned long long hashed = std::hash<std::string_view>{}(address) & 0xffffffffULL;
	std::snprintf(hex.data(), hex.size(), "%08llx", hashed);
	return "lens-row-" + std::string(hex.data()) + "-" + std::to_string(index);
}

namespace {

/// A repeat's `in` cut to the first mostRowViews items: a list written out, or one expression whose value is sliced.
/// @param in The repeat's `in`, as written.
/// @return The cut one, or null where it is neither.
json firstRows(const json& in) {
	if(in.is_array()) {
		json capped = json::array();
		for(std::size_t i = 0; i < in.size() && i < mostRowViews; ++i) capped.push_back(in[i]);
		return capped;
	}
	const std::string inner = in.is_string() ? in.get<std::string>() : std::string();
	if(inner.size() <= 4 || !inner.starts_with("{{") || !inner.ends_with("}}") ||
	   inner.find("{{", 2) != std::string::npos)
		return nullptr;
	return "{{slice(" + inner.substr(2, inner.size() - 4) + ", 0, " + std::to_string(mostRowViews) + ")}}";
}

/// Lays a copy of a repeat out at its own size, out of the layout it was in: no anchors, no growing, and a number for
/// its width and height.
/// @param rows The copy, changed.
void ownSize(json& rows) {
	for(const char* key : {"anchors", "grow", "fill"}) rows.erase(key);
	if(!rows.contains("width") || !rows["width"].is_number()) rows["width"] = 240;
	if(!rows.contains("height") || !rows["height"].is_number()) rows["height"] = 120;
}

} // namespace

json rowViews(const json& node, std::string_view address) {
	if(!node.is_object() || !node.contains("repeat") || !node["repeat"].is_object()) return nullptr;
	json rows = node;
	json& repeat = rows["repeat"];
	json capped = firstRows(repeat.value("in", json()));
	if(capped.is_null()) return nullptr;
	repeat["in"] = std::move(capped);
	if(!repeat.contains("index") || !repeat["index"].is_string()) repeat["index"] = "__lensRow";
	const std::string index = repeat["index"].get<std::string>();
	dropIds(rows);
	ownSize(rows);
	const std::string prefix = rowViewImage(address, 0);
	rows["snapshot"] = "{{'" + prefix.substr(0, prefix.size() - 1) + "' + text(" + index + ")}}";
	return rows;
}

json lensSkipped() { return json{{"when", false}}; }

namespace {

/// Gives a lens the place its collection's node is written at (keptKeys): a place that reads the item is each item's,
/// so it goes with the sizes, and an id each row computes from its item is no id of the collection's.
/// @param node The collection's node.
/// @param run Whether the node is the first of a written run: the room one item takes isn't the run's.
/// @param replacement The lens, changed.
void keepPlace(const json& node, bool run, json& replacement) {
	const auto isEachRows = [](const json& id, const json& repeat) {
		return (!id.is_string() || id.get_ref<const std::string&>().contains("{{")) && readsItem(id, repeat);
	};
	const json noRepeat = json::object();
	const json& repeat = node.contains("repeat") ? node["repeat"] : noRepeat;
	for(const std::string_view key : keptKeys) {
		const auto found = node.find(key);
		if(found == node.end() || (run && key != "id" && key != "slot")) continue;
		if(key == "id" ? !isEachRows(*found, repeat) : !readsItem(*found, repeat))
			replacement[std::string(key)] = *found;
	}
}

} // namespace

json lensReplacement(const json& node, const json& use, const json& parent, bool run) {
	json replacement = use;
	keepPlace(node, run, replacement);
	takeRoom(replacement, parent);
	if(replacement.contains("with") && isShortRoom(parent)) replacement["with"]["short"] = true;
	const json& map = use.contains("with") ? use["with"].value("map", json::object()) : json::object();
	if(map.is_object() && map.value("image", json()) == json(rowViewField) && use.contains(lensOfKey))
		if(json rows = rowViews(node, use[lensOfKey].get<std::string>()); !rows.is_null())
			replacement["children"] = json::array({std::move(rows)});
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

/// Finds a component of a document named like one of the kit's lenses, or the header each of them shows. A document's
/// own component wins over the library's, so it would be shown, and could write, as the lens a person chose.
/// @param document The document.
/// @return The problem, or nothing.
std::optional<LensNameProblem> definesKitLens(const json& document) {
	const auto components = document.is_object() ? document.find("components") : document.end();
	if(components == document.end() || !components->is_object()) return std::nullopt;
	for(const auto& [name, component] : components->items())
		if((name.starts_with("lens.") || name == "lensHeader") && libraryComponent(name))
			return LensNameProblem{"components." + name,
			                       "'" + name +
			                           "' is the kit's, part of a person's own view: a document can't define it"};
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
