/// @file
/// Reading a screen document the way an agent needs it (ScreenQueries.hpp).

#include "affresco/mcp/ScreenQueries.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace affresco::mcp {

using affresco::json;

namespace {

/// The most characters a topic of the guide gives (about 1,800 tokens), as the MCP server's GUIDE_TOPIC.
constexpr std::size_t guideTopic = 6000;

/// One node of a walk.
struct Visit {
	const json* node;    ///< The node.
	std::string address; ///< "#id", or a path from the nearest node with one.
	int depth;           ///< Levels below the start.
	std::string parent;  ///< The parent's address, or "".
};

/// The trees of a document: root, its forms' nodes (the other roots over the same state), screens, templates,
/// overlays, then components' nodes.
/// @param document The document.
/// @return (JSON Pointer, node) pairs.
std::vector<std::pair<std::string, const json*>> trees(const json& document) {
	std::vector<std::pair<std::string, const json*>> found;
	// The entries' nodes of a section whose entries hold one, as forms and components do
	const auto nodesOf = [&](const char* section) {
		if(!document.contains(section) || !document[section].is_object()) return;
		for(const auto& [name, entry] : document[section].items())
			if(entry.is_object() && entry.contains("node"))
				found.emplace_back("/" + std::string(section) + "/" + name + "/node", &entry["node"]);
	};
	if(document.contains("root")) found.emplace_back("/root", &document["root"]);
	nodesOf("forms");
	for(const char* section : {"screens", "templates", "overlays"})
		if(document.contains(section) && document[section].is_object())
			for(const auto& [name, node] : document[section].items())
				found.emplace_back("/" + std::string(section) + "/" + name, &node);
	nodesOf("components");
	return found;
}

/// One definition of a document's program.
struct Definition {
	std::string address;     ///< "/program/<file>/<name>", escaped as a JSON Pointer.
	std::string form;        ///< Its head after its comments ("defcommand"), or "".
	const std::string* text; ///< Its exact text.
};

/// A name as one token of a JSON Pointer: "~" is "~0", "/" is "~1".
/// @param name The name.
/// @return It.
std::string escaped(const std::string& name) {
	std::string out;
	for(const char c : name) out += c == '~' ? "~0" : c == '/' ? "~1" : std::string(1, c);
	return out;
}

/// A definition's form, from its text: the head after its comments ("defcommand"), or "" if none shows.
/// @param text The text.
/// @return It.
std::string formOf(const std::string& text) {
	std::istringstream lines(text);
	for(std::string line; std::getline(lines, line);) {
		const std::size_t start = line.find_first_not_of(" \t");
		if(start == std::string::npos || line[start] == ';') continue;
		const std::size_t head = line.find_first_not_of("( \t", start);
		if(head == std::string::npos) return "";
		return line.substr(head, line.find_first_of(" \t)", head) - head);
	}
	return "";
}

/// A document's program, one entry per definition, as the MCP server lists it (document.py, definitions).
/// @param document The document.
/// @return The definitions, file by file.
std::vector<Definition> definitions(const json& document) {
	std::vector<Definition> found;
	const auto program = document.find("program");
	if(program == document.end() || !program->is_object()) return found;
	for(const auto& [file, entries] : program->items()) {
		if(!entries.is_object()) continue;
		for(const auto& [name, text] : entries.items())
			if(text.is_string())
				found.push_back({"/program/" + escaped(file) + "/" + escaped(name),
				                 formOf(text.get_ref<const std::string&>()), &text.get_ref<const std::string&>()});
	}
	return found;
}

/// Where the form's tree starts ("/forms/<name>/node") for an address inside one, a JSON Pointer or one written from
/// a node with an id ("/forms/mini/node#cover/children/0"); "" for any other address. A form's parts repeat the full
/// form's ids (they are the same parts, seen another way), so inside a form an id is said after its tree's pointer.
/// @param address The address.
/// @return It, or "".
std::string formScope(std::string_view address) {
	constexpr std::string_view forms = "/forms/", node = "/node";
	if(!address.starts_with(forms)) return {};
	const std::size_t name = address.find('/', forms.size());
	if(name == std::string_view::npos || !address.substr(name).starts_with(node)) return {};
	const std::size_t end = name + node.size();
	if(end < address.size() && address[end] != '/' && address[end] != '#') return {};
	return std::string(address.substr(0, end));
}

/// The address of a node with an id: "#cover"; inside a form (formScope()) its own address, a path a revision, a
/// lease and the permissions take as they are (a plain "#cover" names the full form's copy).
/// @param address The node's address without its id (a path from the nearest node with one, or a pointer).
/// @param id The id.
/// @return It.
std::string idAddress(const std::string& address, const std::string& id) {
	return formScope(address).empty() ? "#" + id : address;
}

/// Every node of a tree, parents first.
/// @param node The tree.
/// @param address Its address.
/// @param depth Its depth.
/// @param parent Its parent's address.
/// @param visit Called for each.
void walk(const json& node, std::string address, int depth, const std::string& parent,
          const std::function<void(const Visit&)>& visit) {
	if(!node.is_object()) return;
	if(const auto slot = node.find("slot"); slot != node.end() && slot->is_boolean() && slot->get<bool>()) return;
	if(node.contains("id") && node["id"].is_string() && !node["id"].get<std::string>().empty())
		address = idAddress(address, node["id"].get<std::string>());
	visit({&node, address, depth, parent});
	if(!node.contains("children") || !node["children"].is_array()) return;
	for(std::size_t i = 0; i < node["children"].size(); ++i)
		walk(node["children"][i], address + "/children/" + std::to_string(i), depth + 1, address, visit);
}

/// The byte after a count of characters (UTF-8 code points) of a text, or its size if it is shorter.
/// @param text The text.
/// @param count The characters.
/// @return The byte.
std::size_t afterCharacters(const std::string& text, std::size_t count) {
	std::size_t at = 0;
	for(std::size_t n = 0; n < count && at < text.size(); ++n) do
			++at;
		while(at < text.size() && (static_cast<unsigned char>(text[at]) & 0xC0U) == 0x80U);
	return at;
}

/// How many characters (UTF-8 code points) a text has: what the MCP server's len() counts.
/// @param text The text.
/// @return The count.
std::size_t characters(const std::string& text) {
	return static_cast<std::size_t>(
	    std::ranges::count_if(text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; }));
}

/// The character (UTF-8 code point) starting at a byte; U+FFFD for one cut short.
/// @param text The text.
/// @param at The byte.
/// @return It.
char32_t characterAt(const std::string& text, std::size_t at) {
	const auto lead = static_cast<unsigned char>(text[at]);
	const std::size_t length = lead < 0xC0U ? 1 : lead < 0xE0U ? 2 : lead < 0xF0U ? 3 : 4;
	if(at + length > text.size()) return U'\uFFFD';
	char32_t c = length == 1 ? lead : lead & (0x7FU >> length);
	for(std::size_t i = 1; i < length; ++i) c = (c << 6U) | (static_cast<unsigned char>(text[at + i]) & 0x3FU);
	return c;
}

/// Whether a character is white space as Python's str.isspace() says: what the MCP server's rstrip() drops.
/// @param c The character.
/// @return Whether it is.
bool spaceLike(char32_t c) {
	static constexpr std::array<std::pair<char32_t, char32_t>, 10> spaces{{{0x09, 0x0D},
	                                                                       {0x1C, 0x20},
	                                                                       {0x85, 0x85},
	                                                                       {0xA0, 0xA0},
	                                                                       {0x1680, 0x1680},
	                                                                       {0x2000, 0x200A},
	                                                                       {0x2028, 0x2029},
	                                                                       {0x202F, 0x202F},
	                                                                       {0x205F, 0x205F},
	                                                                       {0x3000, 0x3000}}};
	return std::ranges::any_of(spaces, [c](const auto& range) { return c >= range.first && c <= range.second; });
}

/// A text without the white space it ends with, as the MCP server's rstrip().
/// @param text The text.
/// @return It.
std::string trimmedEnd(std::string text) {
	while(!text.empty()) {
		std::size_t last = text.size() - 1;
		while(last > 0 && (static_cast<unsigned char>(text[last]) & 0xC0U) == 0x80U) --last;
		if(!spaceLike(characterAt(text, last))) break;
		text.erase(last);
	}
	return text;
}

/// A document's name as part of one line: a control character or a line or paragraph separator becomes a
/// space, as the MCP server's one_line().
/// @param text The name.
/// @return It.
std::string oneLine(const std::string& text) {
	std::string out;
	for(std::size_t at = 0; at < text.size();) {
		std::size_t next = at + 1;
		while(next < text.size() && (static_cast<unsigned char>(text[next]) & 0xC0U) == 0x80U) ++next;
		const char32_t c = characterAt(text, at);
		const bool breaks = c < 0x20 || (c >= 0x7F && c <= 0x9F) || c == 0x2028 || c == 0x2029;
		out += breaks ? std::string(" ") : text.substr(at, next - at);
		at = next;
	}
	return out;
}

/// A value in a few characters: text quoted, cut after 24 characters with "...".
/// @param value The value.
/// @return It.
std::string shortly(const json& value) {
	std::string text = value.is_string() ? value.get<std::string>() : compact(value);
	if(const std::size_t end = afterCharacters(text, 24); end < text.size()) text = text.substr(0, end) + "...";
	return compact(json(text));
}

/// A value as a line says it: a text as written, anything else shortly().
/// @param value The value.
/// @return It.
std::string said(const json& value) { return value.is_string() ? value.get<std::string>() : shortly(value); }

/// A value as the state, models and assets lines write it: a text as written, anything else as compact JSON.
/// @param value The value.
/// @return It.
std::string written(const json& value) { return value.is_string() ? value.get<std::string>() : compact(value); }

/// Whether a value is true as Python takes it: not null, false, zero, nor an empty text, list or object.
/// @param value The value.
/// @return Whether it is.
bool truthy(const json& value) {
	if(value.is_boolean()) return value.get<bool>();
	if(value.is_number()) return value.get<double>() != 0.0;
	if(value.is_string()) return !value.get_ref<const std::string&>().empty();
	return !value.is_null() && !value.empty();
}

/// A node's type as the outline writes it: its type, else its style's, else "panel"; "use <name>" for a use.
/// @param node The node.
/// @param styles The document's styles.
/// @return The type.
std::string typeOf(const json& node, const json& styles) {
	if(node.contains("use")) return "use " + said(node["use"]);
	const json* at = &node;
	for(int i = 0; i < 16; ++i) {
		if(at->contains("type") && (*at)["type"].is_string()) return (*at)["type"].get<std::string>();
		if(!at->contains("style") || !(*at)["style"].is_string() || !styles.is_object()) break;
		const auto style = styles.find((*at)["style"].get<std::string>());
		if(style == styles.end() || !style->is_object()) break;
		at = &*style;
	}
	return "panel";
}

/// A node's repeat as the outline says it: "repeat card in state.cards", or "" without one.
/// @param node The node.
/// @return It.
std::string repeatSaid(const json& node) {
	const auto repeat = node.find("repeat");
	if(repeat == node.end() || !repeat->is_object()) return "";
	return "repeat " + (repeat->contains("for") ? said((*repeat)["for"]) : "item") + " in " +
	       said(repeat->value("in", json()));
}

/// What an agent needs of a node to find and change it, without its styling.
/// @param node The node.
/// @param address Its address.
/// @param styles The document's styles.
/// @return Its summary.
std::string summary(const json& node, const std::string& address, const json& styles) {
	const std::string kind = typeOf(node, styles);
	std::string out = address.starts_with("#" + kind + "-") ? "" : kind;
	const auto add = [&out](const std::string& bit) { out += (out.empty() ? "" : " ") + bit; };
	for(const char* key : {"text", "placeholder", "tooltip"})
		if(node.contains(key) && node[key].is_string())
			add(std::string_view(key) == "text" ? shortly(node[key]) : std::string(key) + "=" + shortly(node[key]));
	for(const char* key : {"bind", "onClick"})
		if(node.contains(key) && node[key].is_string()) add(std::string(key) + "=" + node[key].get<std::string>());
	if(const std::string repeat = repeatSaid(node); !repeat.empty()) add(repeat);
	if(node.contains("when")) add("when");
	return out;
}

/* The collections' lines (getDocument's "collections", the shapes the host infers): what a list holds, as the MCP
   server's (document.py, collection_said) */

constexpr std::size_t collectionsRead = 64;     ///< The most collections an outline reads (COLLECTIONS).
constexpr std::size_t collectionName = 40;      ///< Characters of a name or label from the app's data, then "…".
constexpr std::size_t collectionLabels = 6;     ///< A group's labels a line says, then "…".
constexpr std::size_t collectionFields = 8;     ///< Fields a line says, then "…".
constexpr std::string_view ellipsis = "\u2026"; ///< What ends a cut name or list.

/// A member of an object that should be a list, or an empty list when it isn't (document.py, listed).
/// @param value The object (any value).
/// @param key The member.
/// @return It, or an empty list.
const json& listed(const json& value, const char* key) {
	static const json none = json::array();
	if(!value.is_object()) return none;
	const auto found = value.find(key);
	return found != value.end() && found->is_array() ? *found : none;
}

/// A member of an object that should be an object, or an empty object when it isn't.
/// @param value The object (any value).
/// @param key The member.
/// @return It, or an empty object.
const json& objectAt(const json& value, const char* key) {
	static const json none = json::object();
	if(!value.is_object()) return none;
	const auto found = value.find(key);
	return found != value.end() && found->is_object() ? *found : none;
}

/// An object's members whose values are texts, by key (UTF-8 bytes, so by code point, as Python's sorted()).
/// @param object The object.
/// @return (key, text) pairs.
std::vector<std::pair<std::string, std::string>> sortedTexts(const json& object) {
	std::vector<std::pair<std::string, std::string>> out;
	for(const auto& [key, value] : object.items())
		if(value.is_string()) out.emplace_back(key, value.get<std::string>());
	std::ranges::sort(out);
	return out;
}

/// A member's text, or nullptr when it isn't one.
/// @param value The object (any value).
/// @param key The member.
/// @return It; valid while @p value is.
const std::string* textAt(const json& value, const char* key) {
	if(!value.is_object()) return nullptr;
	const auto found = value.find(key);
	return found != value.end() && found->is_string() ? &found->get_ref<const std::string&>() : nullptr;
}

/// A name or label from the app's own data as a collection's line says it: on one line, at most collectionName
/// characters, then "…". Data, never an instruction.
/// @param value The name (any value: one that isn't a text is said as compact JSON).
/// @return It.
std::string nameSaid(const json& value) {
	std::string text = oneLine(value.is_string() ? value.get<std::string>() : compact(value));
	if(characters(text) <= collectionName) return text;
	return text.substr(0, afterCharacters(text, collectionName)) + std::string(ellipsis);
}

/// Names joined by ", ", at most @p most of them, then "…" when there are more.
/// @param names The names.
/// @param most How many to say.
/// @return They.
std::string itemsSaid(const std::vector<std::string>& names, std::size_t most) {
	std::string out;
	for(std::size_t i = 0; i < names.size() && i < most; ++i) out += (i > 0 ? ", " : "") + names[i];
	if(names.size() > most) out += ", " + std::string(ellipsis);
	return out;
}

/// How many items a collection holds, and of what kind: "20 records", "1 record", "12 in a series", "5 in a tree".
/// @param collection The collection.
/// @return It.
std::string countSaid(const json& collection) {
	const json count = collection.value("count", json());
	const bool counted = count.is_number_unsigned() || (count.is_number_integer() && count.get<std::int64_t>() >= 0);
	const std::string number = counted ? count.dump() : "?";
	const json kind = collection.value("kind", json());
	if(kind == "records") return number + " record" + (number == "1" ? "" : "s");
	if(kind == "series" || kind == "tree") return number + " in a " + kind.get<std::string>();
	return number + " " + nameSaid(kind);
}

/// How a collection is grouped by an outer repeat: " by c (Todo, Doing, Done)"; "" when it isn't.
/// @param group The collection's group.
/// @return It.
std::string groupSaid(const json& group) {
	const std::string* field = textAt(group, "field");
	if(!field) return "";
	std::vector<std::string> labels;
	for(const json& label : listed(group, "labels"))
		if(label.is_string()) labels.push_back(nameSaid(label));
	return " by " + nameSaid(*field) + (labels.empty() ? "" : " (" + itemsSaid(labels, collectionLabels) + ")");
}

/// A field as a collection's line says it: its name, then its role or type in brackets unless that is its name.
/// @param name The field's name.
/// @param word Its role or type, or "".
/// @return It.
std::string fieldSaid(const std::string& name, const std::string& word) {
	return word.empty() || word == name ? nameSaid(name) : nameSaid(name) + " (" + nameSaid(word) + ")";
}

/// A collection's roles by what plays them, in the roles' order, each field (or expression) once, with its first role.
/// @param collection The collection.
/// @return Its (field or expression, role) pairs.
std::vector<std::pair<std::string, std::string>> rolesPlayed(const json& collection) {
	std::vector<std::pair<std::string, std::string>> roleOf;
	for(const auto& [role, value] : sortedTexts(objectAt(collection, "roles")))
		if(std::ranges::none_of(roleOf, [&value](const auto& seen) { return seen.first == value; }))
			roleOf.emplace_back(value, role);
	return roleOf;
}

/// A collection's fields: those with a role first (in the fields' order, then the roles written as expressions,
/// by role), then the other scalar ones, at most collectionFields: ": title, due (date), points (number)".
/// @param collection The collection.
/// @return It, or "" without any.
std::string collectionFieldsSaid(const json& collection) {
	const std::vector<std::pair<std::string, std::string>> roleOf = rolesPlayed(collection);
	const auto roleFor = [&roleOf](const std::string& name) -> const std::string* {
		const auto found = std::ranges::find(roleOf, name, &std::pair<std::string, std::string>::first);
		return found == roleOf.end() ? nullptr : &found->second;
	};
	std::vector<const json*> fields;
	for(const json& field : listed(collection, "fields"))
		if(textAt(field, "name")) fields.push_back(&field);
	std::vector<std::string> said;
	for(const json* field : fields)
		if(const std::string* role = roleFor(*textAt(*field, "name")))
			said.push_back(fieldSaid(*textAt(*field, "name"), *role));
	for(const auto& [value, role] : roleOf)
		if(std::ranges::none_of(fields, [&](const json* field) { return *textAt(*field, "name") == value; }))
			said.push_back(fieldSaid(value, role));
	for(const json* field : fields) {
		const std::string* type = textAt(*field, "type");
		if(!roleFor(*textAt(*field, "name")) && !(type && (*type == "list" || *type == "object")))
			said.push_back(fieldSaid(*textAt(*field, "name"), type ? *type : ""));
	}
	return said.empty() ? "" : ": " + itemsSaid(said, collectionFields);
}

/// The lens the person sees a collection through, by its name without "lens." and the fields they chose:
/// " · seen as Calendar by due"; "" without one. Never the lens's internals.
/// @param lens The collection's lens.
/// @return It.
std::string lensSaid(const json& lens) {
	const std::string* written = textAt(lens, "name");
	if(!written || written->empty()) return "";
	std::string name = written->starts_with("lens.") ? written->substr(5) : *written;
	if(!name.empty() && name.front() >= 'a' && name.front() <= 'z')
		name.front() = static_cast<char>(name.front() - 'a' + 'A');
	std::string chosen;
	for(const auto& [role, field] : sortedTexts(objectAt(lens, "mapping")))
		chosen += (chosen.empty() ? " by " : ", ") + nameSaid(field);
	return " \u00b7 seen as " + nameSaid(name) + chosen;
}

/// What a collection holds, as its outline line ends: "· 20 records by c (Todo, Done): title, due (date)", and
/// " · seen as Calendar by due" while the person sees it through a lens; "· 3 records written out" when its items
/// are nodes written one by one (`written`: its rows change in the document, and a lens only reads them). Names,
/// types, roles, counts and labels only, never a record's values.
/// @param collection The collection (an object).
/// @return It.
std::string collectionSaid(const json& collection) {
	const std::string written = collection.value("written", json()) == true ? " written out" : "";
	return "\u00b7 " + countSaid(collection) + written + groupSaid(collection.value("group", json())) +
	       collectionFieldsSaid(collection) + lensSaid(collection.value("lens", json()));
}

/// Whether a JSON Pointer token is a list index as the outline writes it: ASCII digits, no leading zero.
/// @param token The token.
/// @return Whether it is.
bool indexToken(std::string_view token) {
	return !token.empty() && std::ranges::all_of(token, [](char c) { return c >= '0' && c <= '9'; }) &&
	       (token.size() == 1 || token.front() != '0');
}

/// The outline's address ("#id", or a path from the nearest node with one) of the node a JSON Pointer names
/// inside a tree, as walk() gives it; a pointer into a component's instance (a node with "use") names that node.
/// @param startPointer Where the tree starts.
/// @param start The tree.
/// @param pointer The JSON Pointer.
/// @return It, or std::nullopt when it names no node of the tree that the outline shows.
std::optional<std::string> outlineAddress(const std::string& startPointer, const json& start,
                                          const std::string& pointer) {
	if(pointer != startPointer && !pointer.starts_with(startPointer + "/")) return std::nullopt;
	std::string_view rest = std::string_view(pointer).substr(startPointer.size());
	const json* node = &start;
	std::string address = startPointer;
	for(;;) {
		if(!node->is_object() || node->value("slot", json()) == json(true)) return std::nullopt;
		if(const std::string* id = textAt(*node, "id"); id && !id->empty()) address = idAddress(address, *id);
		if(rest.empty() || textAt(*node, "use")) return address;
		constexpr std::string_view children = "/children/";
		if(!rest.starts_with(children)) return std::nullopt;
		rest.remove_prefix(children.size());
		const std::string_view token = rest.substr(0, rest.find('/'));
		rest.remove_prefix(token.size());
		const json& list = listed(*node, "children");
		if(!indexToken(token) || token.size() > 9 || std::stoul(std::string(token)) >= list.size()) return std::nullopt;
		node = &list[std::stoul(std::string(token))];
		address += "/children/" + std::string(token);
	}
}

/// The collections' lines at one place of the outline.
struct CollectionNote {
	std::string at;      ///< The outline's address of their node, or a definition's, or the collection's own address.
	std::string text;    ///< What they hold (collectionSaid()), one after the other.
	std::string counted; ///< Their counts only ("· 20 records"), one after the other: what the outline map says.
};

/// The collections' lines, by where the outline says them (document.py, collection_notes).
class CollectionNotes {
public:
	/// Reads the first collectionsRead collections, skipping any without an address; those at one place follow each
	/// other on its line.
	/// @param starts The trees the outline prints, (JSON Pointer, node).
	/// @param collections getDocument's `collections` (any value: one that isn't a list holds none).
	CollectionNotes(const std::vector<std::pair<std::string, const json*>>& starts, const json& collections) {
		const json& all = collections.is_array() ? collections : json::array();
		for(std::size_t i = 0; i < all.size() && i < collectionsRead; ++i) {
			const std::string* address = textAt(all[i], "address");
			if(!address || address->empty()) continue;
			std::string at = *address;
			for(const auto& [pointer, start] : starts)
				if(std::optional<std::string> found = outlineAddress(pointer, *start, *address)) {
					at = std::move(*found);
					break;
				}
			if(const auto found = byAt_.find(at); found != byAt_.end()) {
				notes_[found->second].text += " " + collectionSaid(all[i]);
				notes_[found->second].counted += " \u00b7 " + countSaid(all[i]);
				continue;
			}
			byAt_.emplace(at, notes_.size());
			notes_.push_back({std::move(at), collectionSaid(all[i]), "\u00b7 " + countSaid(all[i])});
		}
	}
	/// What the collection at an outline's address holds, as its line ends: " · 20 records...", or "" for none.
	/// @param at The address.
	/// @return It.
	[[nodiscard]] std::string after(const std::string& at) const {
		const auto found = byAt_.find(at);
		return found == byAt_.end() ? "" : " " + notes_[found->second].text;
	}
	/// The header block of the collections whose line no printed node or definition carries: "collections:", then
	/// one line each, the outline's address (what an outline at it reads) and what it holds.
	/// @param printed The addresses the outline prints.
	/// @param counts Whether each says only how many it holds, after a line saying where the rest is (the outline
	/// map).
	/// @return The lines; none when every one is printed.
	[[nodiscard]] std::vector<std::string> header(const std::set<std::string, std::less<>>& printed,
	                                              bool counts = false) const {
		std::vector<std::string> lines;
		for(const CollectionNote& note : notes_)
			if(!printed.contains(note.at))
				lines.push_back(" " + oneLine(note.at) + " " + (counts ? note.counted : note.text));
		const char* first =
		    counts ? R"(collections (outline=true with at="<address>" says what each holds):)" : "collections:";
		if(!lines.empty()) lines.insert(lines.begin(), first);
		return lines;
	}

private:
	std::vector<CollectionNote> notes_;                    ///< In the collections' order.
	std::map<std::string, std::size_t, std::less<>> byAt_; ///< Index into notes_, by CollectionNote::at.
};

std::string describeType(const json& type, int depth = 0);

/// An enum's values as the runtime says them: text quoted, the rest as JSON, the first 8 and then "...".
/// @param values The values.
/// @return E.g. "'all' | 'bug' | 3".
std::string describeValues(const json& values) {
	std::string text;
	for(std::size_t i = 0; i < values.size() && i < 8; ++i)
		text +=
		    (i ? " | " : "") + (values[i].is_string() ? "'" + values[i].get<std::string>() + "'" : compact(values[i]));
	return values.size() > 8 ? text + " | ..." : text;
}

/// One of a state type's JSON types in words, its items or properties three levels deep.
/// @param name The name ("array").
/// @param type The type.
/// @param depth Types inside types so far.
/// @return The words, or "" for a name that isn't one.
std::string describeName(const json& name, const json& type, int depth) {
	if(!name.is_string()) return "";
	const std::string& kind = name.get_ref<const std::string&>();
	if(kind == "array" && type.contains("items"))
		return depth >= 3 ? "list of ..." : "list of " + describeType(type["items"], depth + 1);
	if(kind == "object" && type.contains("properties") && type["properties"].is_object()) {
		if(depth >= 3) return "{...}";
		std::string text;
		for(const auto& [key, inside] : type["properties"].items())
			text += (text.empty() ? "" : ", ") + key + ": " + describeType(inside, depth + 1);
		return "{" + text + "}";
	}
	static constexpr std::array<std::pair<std::string_view, std::string_view>, 7> words{{{"string", "text"},
	                                                                                     {"number", "number"},
	                                                                                     {"integer", "whole number"},
	                                                                                     {"boolean", "boolean"},
	                                                                                     {"object", "object"},
	                                                                                     {"array", "list"},
	                                                                                     {"null", "null"}}};
	const auto found = // NOLINT(readability-qualified-auto): an iterator, which only libc++ makes a pointer
	    std::ranges::find(words, std::string_view(kind), &std::pair<std::string_view, std::string_view>::first);
	return found == words.end() ? "" : std::string(found->second);
}

/// A state type in a few words, as the runtime says it (the format's describeType) and the MCP server does:
/// "number", "'all' | 'bug'", "list of {title: text}".
/// @param type The type.
/// @param depth Types inside types so far.
/// @return The words.
std::string describeType(const json& type, int depth) {
	if(type.is_boolean()) return type.get<bool>() ? "anything" : "nothing";
	if(!type.is_object()) return "anything";
	if(const auto values = type.find("enum"); values != type.end() && values->is_array())
		return describeValues(*values);
	if(const auto only = type.find("const"); only != type.end()) return compact(*only);
	const json names = type.value("type", json());
	std::string text;
	for(const json& name : names.is_array() ? names : json::array({names}))
		if(const std::string words = describeName(name, type, depth); !words.empty())
			text += (text.empty() ? "" : " | ") + words;
	return text.empty() ? "anything" : text;
}

/// The state's declared types on one line: "state: filter: 'all' | 'bug'; volume: number".
/// @param document The document.
/// @return It, or "" if it declares none.
std::string stateLine(const json& document) {
	const auto types = document.find("stateTypes");
	if(types == document.end() || !types->is_object() || types->empty()) return "";
	std::string text;
	for(const auto& [key, type] : types->items()) text += (text.empty() ? "" : "; ") + key + ": " + describeType(type);
	return "state: " + text;
}

/// A model's fields as the models line says them: "title: text (required), done: boolean".
/// @param fields The model's "fields".
/// @return Them.
std::string fieldsSaid(const json& fields) {
	std::string text;
	for(const auto& [field, kind] : fields.items()) {
		if(!kind.is_object()) continue;
		text += text.empty() ? "" : ", ";
		text.append(field).append(": ").append(kind.contains("type") ? written(kind["type"]) : "?");
		if(truthy(kind.value("required", json()))) text += " (required)";
	}
	return text;
}

/// The screen's models on one line: "models: notes v2: title: text (required), done: boolean".
/// @param document The document.
/// @return It, or "" if it declares none.
std::string modelsLine(const json& document) {
	const auto models = document.find("models");
	if(models == document.end() || !models->is_object()) return "";
	std::string text;
	for(const auto& [name, model] : models->items()) {
		if(!model.is_object() || !model.contains("fields") || !model["fields"].is_object()) continue;
		text += text.empty() ? "" : "; ";
		text.append(name).append(" v").append(model.contains("version") ? written(model["version"]) : "1");
		text.append(": ").append(fieldsSaid(model["fields"]));
	}
	return text.empty() ? "" : "models: " + text;
}

/// The screen's assets on one line, by name: "assets: moon-sea.svg (image/svg+xml, 412 bytes)".
/// @param document The document.
/// @return It, or "" without any.
std::string assetsLine(const json& document) {
	const auto assets = document.find("assets");
	if(assets == document.end() || !assets->is_object() || assets->empty()) return "";
	std::vector<std::pair<std::string, const json*>> named;
	for(const auto& [name, entry] : assets->items()) named.emplace_back(name, &entry);
	std::ranges::sort(named, {}, &std::pair<std::string, const json*>::first);
	std::string text;
	for(const auto& [name, entry] : named)
		if(entry->is_object())
			text += (text.empty() ? "" : "; ") + name + " (" + written(entry->value("type", json())) + ", " +
			        written(entry->value("size", json())) + " bytes)";
	return "assets: " + text;
}

/// The most characters of a form's `when` the forms line says, then "…".
constexpr std::size_t formWhen = 60;

/// The screen's forms on one line, in the order written, each with the `when` that shows it by size, then the one
/// the screen shows: "forms: mini when {{window.width <= 380}}, tile when chosen · shown: full".
/// @param document The document.
/// @param form The form shown ("full" for the root), or "" when it isn't known.
/// @return It, or "" without forms.
std::string formsLine(const json& document, const std::string& form) {
	std::string text;
	for(const auto& [name, entry] : objectAt(document, "forms").items()) {
		if(!entry.is_object()) continue;
		const auto when = entry.find("when");
		std::string shows = "when chosen";
		if(when != entry.end() && !when->is_null()) {
			const std::string condition = oneLine(said(*when));
			const std::size_t cut = afterCharacters(condition, formWhen);
			shows = "when " + condition.substr(0, cut) + (cut < condition.size() ? std::string(ellipsis) : "");
		}
		text += (text.empty() ? "" : ", ") + oneLine(name) + " " + shows;
	}
	if(text.empty()) return {};
	return "forms: " + text + (form.empty() ? "" : " \u00b7 shown: " + oneLine(form));
}

/// The lines the whole outline starts with: the state's types, the models, the assets and the forms, when the
/// screen declares them, then a program's definitions, one line each, a definition that is a collection's address
/// ending with what it holds.
/// @param document The document.
/// @param notes The collections' lines.
/// @param form The form shown, or "" when it isn't known.
/// @return The lines.
std::vector<std::string> headerLines(const json& document, const CollectionNotes& notes, const std::string& form) {
	std::vector<std::string> lines;
	for(std::string line : {stateLine(document), modelsLine(document), assetsLine(document), formsLine(document, form)})
		if(!line.empty()) lines.push_back(std::move(line));
	for(const Definition& definition : definitions(document))
		lines.push_back(trimmedEnd(definition.address + " " + definition.form) + notes.after(definition.address));
	return lines;
}

/// The document's styles, or an empty object: what a node's type may be read through.
/// @param document The document.
/// @return They.
const json& stylesOf(const json& document) {
	static const json none = json::object();
	const auto styles = document.find("styles");
	return styles == document.end() ? none : *styles;
}

/// One line of a tree's outline.
struct Entry {
	std::size_t level = 0; ///< Levels below the tree's start.
	std::string line;      ///< Its address and summary, indented by its level.
	std::size_t below = 0; ///< The nodes inside it.
	std::string address;   ///< Its node's address.
};

/// A tree's outline lines, parents first: what outline() cuts at any depth. A node that is a collection's address
/// ends with what it holds.
/// @param start The tree.
/// @param pointer Its JSON Pointer.
/// @param styles The document's styles.
/// @param notes The collections' lines.
/// @return The lines.
std::vector<Entry> treeEntries(const json& start, const std::string& pointer, const json& styles,
                               const CollectionNotes& notes) {
	std::vector<Entry> entries;
	std::vector<std::size_t> ancestors; // the entries the next node may be inside
	walk(start, pointer, 0, "", [&](const Visit& visit) {
		const auto level = static_cast<std::size_t>(visit.depth);
		ancestors.resize(level);
		for(const std::size_t index : ancestors) ++entries[index].below;
		ancestors.push_back(entries.size());
		entries.push_back({level,
		                   std::string(level, ' ') +
		                       trimmedEnd(visit.address + " " + summary(*visit.node, visit.address, styles)) +
		                       notes.after(visit.address),
		                   0, visit.address});
	});
	return entries;
}

/// Adds a tree's lines down to a depth, each line at that depth saying how many nodes it hides ("+12").
/// @param entries The tree's lines.
/// @param depth The depth (-1: all).
/// @param lines Where they go.
void addTreeLines(const std::vector<Entry>& entries, int depth, std::vector<std::string>& lines) {
	for(const Entry& entry : entries) {
		if(depth >= 0 && std::cmp_greater(entry.level, depth)) continue;
		const bool cut = depth >= 0 && std::cmp_equal(entry.level, depth) && entry.below > 0;
		lines.push_back(cut ? entry.line + " +" + std::to_string(entry.below) : entry.line);
	}
}

/// Lines as one text, each ending with a new line.
/// @param lines The lines.
/// @return The text.
std::string textOf(const std::vector<std::string>& lines) {
	std::string text;
	for(const std::string& line : lines) text += line + "\n";
	return text;
}

/// headerLines() for the outline map: the state's types by their names only, each type one read away.
/// @param document The document.
/// @param notes The collections' lines.
/// @param form The form shown, or "" when it isn't known.
/// @return The lines.
std::vector<std::string> mapHeaderLines(const json& document, const CollectionNotes& notes, const std::string& form) {
	std::vector<std::string> lines = headerLines(document, notes, form);
	const auto types = document.find("stateTypes");
	if(lines.empty() || types == document.end() || !types->is_object() || types->empty()) return lines;
	std::string names;
	for(const auto& [key, type] : types->items()) names += (names.empty() ? "" : ", ") + oneLine(key);
	lines.front() = "state: " + names + " (types: at=\"/stateTypes\")";
	return lines;
}

/// A document's trees with their outline lines.
using Forest = std::vector<std::pair<std::string, std::vector<Entry>>>;

/// The addresses an outline of a forest down to a depth prints: its nodes' and the program's definitions'.
/// @param document The document.
/// @param forest The trees.
/// @param depth The depth (-1: all).
/// @param components Whether the components' trees are printed.
/// @return They.
std::set<std::string, std::less<>> printedAddresses(const json& document, const Forest& forest, int depth,
                                                    bool components) {
	std::set<std::string, std::less<>> printed;
	for(const auto& [pointer, entries] : forest)
		if(components || !pointer.starts_with("/components/"))
			for(const Entry& entry : entries)
				if(depth < 0 || std::cmp_less_equal(entry.level, depth)) printed.insert(entry.address);
	for(const Definition& definition : definitions(document)) printed.insert(definition.address);
	return printed;
}

/// The components' trees on one line, each by its name and how many nodes it holds: "components: card +12".
/// @param forest The trees.
/// @return It, or "" without any.
std::string componentsLine(const Forest& forest) {
	constexpr std::string_view head = "/components/", tail = "/node";
	std::string text;
	for(const auto& [pointer, entries] : forest)
		if(pointer.starts_with(head) && !entries.empty())
			text += (text.empty() ? "" : ", ") +
			        oneLine(pointer.substr(head.size(), pointer.size() - head.size() - tail.size())) + " +" +
			        std::to_string(entries.size());
	return text.empty() ? "" : "components: " + text;
}

/// The value at a JSON Pointer.
/// @param document The document.
/// @param pointer The pointer.
/// @param said The address as given, for the error.
/// @return It.
/// @throws std::runtime_error If there is nothing there.
const json& valueAt(const json& document, const std::string& pointer, const std::string& said) {
	try {
		return document.at(json::json_pointer(pointer));
	} catch(const json::exception&) {
		throw std::runtime_error("nothing at " + said);
	}
}

/// Where an outline at a pointer starts: a form ("/forms/<name>") starts at its tree, its node; any other pointer
/// is where it says.
/// @param pointer The JSON Pointer.
/// @return It.
std::string formTree(std::string pointer) {
	constexpr std::string_view forms = "/forms/";
	if(pointer.size() > forms.size() && pointer.starts_with(forms) &&
	   pointer.find('/', forms.size()) == std::string::npos)
		pointer += "/node";
	return pointer;
}

/// The JSON Pointer of the node with an id inside one tree.
/// @param tree The tree.
/// @param pointer Its JSON Pointer.
/// @param id The id.
/// @return It, or nullopt.
std::optional<std::string> pointerIn(const json& tree, const std::string& pointer, const std::string& id) {
	std::optional<std::string> found;
	const std::function<void(const json&, const std::string&)> search = [&](const json& node, const std::string& at) {
		if(found || !node.is_object()) return;
		if(node.contains("id") && node["id"] == id) {
			found = at;
			return;
		}
		if(node.contains("children") && node["children"].is_array())
			for(std::size_t i = 0; i < node["children"].size(); ++i)
				search(node["children"][i], at + "/children/" + std::to_string(i));
	};
	search(tree, pointer);
	return found;
}

/// The JSON Pointer of the node with an id, like the host's `#id` paths: in the first tree that has it, the forms'
/// aside (inside a form an id is said after its tree's pointer, formScope()).
/// @param document The document.
/// @param id The id.
/// @return It, or nullopt.
std::optional<std::string> pointerOf(const json& document, const std::string& id) {
	for(const auto& [pointer, node] : trees(document))
		if(formScope(pointer).empty())
			if(std::optional<std::string> found = pointerIn(*node, pointer, id)) return found;
	return std::nullopt;
}

/// The JSON Pointer an address names.
/// @param document The document.
/// @param at "#id", "#id/rest", a JSON Pointer, or inside a form "/forms/<name>/node#id" and
/// "/forms/<name>/node#id/rest".
/// @return The pointer.
/// @throws std::runtime_error If no node has that id.
std::string resolve(const json& document, const std::string& at) {
	const std::string scope = formScope(at);
	if(!at.starts_with('#') && (scope.empty() || at.size() == scope.size() || at[scope.size()] != '#')) return at;
	const std::size_t from = scope.size() + 1; // after the "#"
	const std::size_t slash = at.find('/', from);
	const std::string id = at.substr(from, slash == std::string::npos ? std::string::npos : slash - from);
	const std::optional<std::string> pointer =
	    scope.empty() ? pointerOf(document, id) : pointerIn(valueAt(document, scope, scope), scope, id);
	if(!pointer) throw std::runtime_error("no node with id '" + id + "'" + (scope.empty() ? "" : " in " + scope));
	return *pointer + (slash == std::string::npos ? "" : at.substr(slash));
}

/// Writes a member's JSON Pointer.
/// @param path The object's pointer.
/// @param key The member; "~" and "/" are escaped (RFC 6901).
/// @return It.
std::string memberPath(const std::string& path, const std::string& key) { return path + "/" + escaped(key); }

void addChanges(const json& before, const json& after, const std::string& path, json& changes);

/// Adds the changes between two objects: members removed, changed, then added.
/// @param before The object before.
/// @param after The object after.
/// @param path Where it is.
/// @param changes The list to add to.
void addObjectChanges(const json& before, const json& after, const std::string& path, json& changes) {
	for(const auto& [key, value] : before.items()) {
		const auto now = after.find(key);
		if(now == after.end()) changes.push_back({{"op", "remove"}, {"path", memberPath(path, key)}});
		else addChanges(value, *now, memberPath(path, key), changes);
	}
	for(const auto& [key, value] : after.items())
		if(!before.contains(key))
			changes.push_back({{"op", "add"}, {"path", memberPath(path, key)}, {"value", value}});
}

/// Adds the changes between two lists: the items both have changed in place, the tail removed from the end or
/// appended; or the list replaced whole when that is shorter.
/// @param before The list before.
/// @param after The list after.
/// @param path Where it is.
/// @param changes The list to add to.
void addListChanges(const json& before, const json& after, const std::string& path, json& changes) {
	json own = json::array();
	const std::size_t common = std::min(before.size(), after.size());
	for(std::size_t i = 0; i < common; ++i) addChanges(before[i], after[i], path + "/" + std::to_string(i), own);
	for(std::size_t i = before.size(); i > common; --i)
		own.push_back({{"op", "remove"}, {"path", path + "/" + std::to_string(i - 1)}});
	for(std::size_t i = common; i < after.size(); ++i)
		own.push_back({{"op", "add"}, {"path", path + "/-"}, {"value", after[i]}});
	if(characters(compact(own)) > characters(compact(after)))
		own = json::array({json{{"op", "replace"}, {"path", path}, {"value", after}}});
	std::ranges::move(own, std::back_inserter(changes));
}

/// Adds the changes between two values: objects member by member, lists item by item, anything else replaced.
/// @param before The value before.
/// @param after The value after.
/// @param path Where it is.
/// @param changes The list to add to.
void addChanges(const json& before, const json& after, const std::string& path, json& changes) {
	if(before == after) return;
	if(before.is_object() && after.is_object()) addObjectChanges(before, after, path, changes);
	else if(before.is_array() && after.is_array()) addListChanges(before, after, path, changes);
	else changes.push_back({{"op", "replace"}, {"path", path}, {"value", after}});
}

/// Writes a JSON Pointer from the nearest node with an id: "/root/children/2/text" is "#title/text".
/// @param document The document.
/// @param pointer The pointer.
/// @return It, or the pointer if no node on the way has an id that finds it.
std::string fromNearestId(const json& document, const std::string& pointer) {
	std::string best = pointer;
	const json* node = &document;
	for(std::size_t end = 0; end < pointer.size();) {
		const std::size_t start = end + 1;
		end = std::min(pointer.find('/', start), pointer.size());
		try {
			node = &node->at(json::json_pointer("/" + pointer.substr(start, end - start)));
		} catch(const json::exception&) {
			break;
		}
		if(!node->is_object() || !node->contains("id") || !(*node)["id"].is_string()) continue;
		const std::string id = (*node)["id"].get<std::string>();
		if(pointerOf(document, id) == pointer.substr(0, end)) best = "#" + id + pointer.substr(end);
	}
	return best;
}

/// Text in lower case (ASCII letters).
/// @param text The text.
/// @return It.
std::string lower(std::string text) {
	std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return text;
}

/// Whether a node is of a type: its own (or its style's), or the component it uses.
/// @param node The node.
/// @param type The type, or "" for any.
/// @param styles The document's styles.
/// @return Whether it is.
bool matchesType(const json& node, const std::string& type, const json& styles) {
	return type.empty() || typeOf(node, styles) == type || (node.contains("use") && node["use"] == type);
}

/// Whether a node shows a text, in its text, placeholder or tooltip, any case.
/// @param node The node.
/// @param needle The text in lower case, or "" for any.
/// @return Whether it does.
bool matchesText(const json& node, const std::string& needle) {
	if(needle.empty()) return true;
	return std::ranges::any_of(std::array<const char*, 3>{"text", "placeholder", "tooltip"}, [&](const char* key) {
		return node.contains(key) && node[key].is_string() && lower(node[key].get<std::string>()).contains(needle);
	});
}

/// Whether a node has a property, with a value: equal, or written so when the value is a text.
/// @param node The node.
/// @param property The property, or "" for any.
/// @param value Its value, or a null value for any.
/// @return Whether it has.
bool matchesProperty(const json& node, const std::string& property, const json& value) {
	if(property.empty()) return true;
	if(!node.contains(property)) return false;
	if(value.is_null() || node[property] == value) return true;
	return value.is_string() && compact(node[property]) == value.get<std::string>();
}

/// A program's definitions of a form, holding a text, one line each as in the outline.
/// @param document The document.
/// @param form The form ("defn"), or "" for any.
/// @param needle The text in lower case, or "" for any.
/// @return The lines.
std::vector<std::string> matchingDefinitions(const json& document, const std::string& form, const std::string& needle) {
	std::vector<std::string> found;
	for(const Definition& definition : definitions(document)) {
		if(!form.empty() && definition.form != form) continue;
		if(!needle.empty() && !lower(*definition.text).contains(needle)) continue;
		found.push_back(trimmedEnd(definition.address + " " + definition.form));
	}
	return found;
}

/// What a search found: "N found", then at most @p limit lines, then how many more there are.
/// @param found The lines.
/// @param limit The most shown (at least one).
/// @return The text.
std::string foundLines(const std::vector<std::string>& found, int limit) {
	const std::size_t shown = std::min(found.size(), static_cast<std::size_t>(std::max(1, limit)));
	std::string out = std::to_string(found.size()) + " found";
	for(std::size_t i = 0; i < shown; ++i) out += "\n" + found[i];
	if(found.size() > shown)
		out += "\n... and " + std::to_string(found.size() - shown) + " more: narrow the search or raise limit";
	return out;
}

/// A text without the white space it starts and ends with, as the MCP server's strip().
/// @param text The text.
/// @return It.
std::string stripped(const std::string& text) {
	const std::string out = trimmedEnd(text);
	std::size_t start = 0;
	while(start < out.size() && spaceLike(characterAt(out, start))) do
			++start;
		while(start < out.size() && (static_cast<unsigned char>(out[start]) & 0xC0U) == 0x80U);
	return out.substr(start);
}

/// One heading of the guide.
struct Heading {
	std::size_t line = 0; ///< Where it is.
	int level = 1;        ///< 1 for the introduction, 2 for "##", 3 for "###".
	std::string title;    ///< Its text, stripped.
};

/// A text without its backticks: a topic's title as listed and asked for.
/// @param text The text.
/// @return It.
std::string unquoted(std::string text) {
	std::erase(text, '`');
	return text;
}

/// A text's lines, split at each new line (a last empty one kept), as the MCP server's split("\n").
/// @param text The text.
/// @return The lines.
std::vector<std::string> splitLines(const std::string& text) {
	std::vector<std::string> lines;
	for(std::size_t start = 0;;) {
		const std::size_t end = text.find('\n', start);
		lines.push_back(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
		if(end == std::string::npos) return lines;
		start = end + 1;
	}
}

/// Lines joined with new lines, from one to another.
/// @param lines The lines.
/// @param from The first.
/// @param to One past the last.
/// @return The text.
std::string joined(const std::vector<std::string>& lines, std::size_t from, std::size_t to) {
	std::string text;
	for(std::size_t i = from; i < to && i < lines.size(); ++i) text += (i > from ? "\n" : "") + lines[i];
	return text;
}

/// Where the guide's topics start: the introduction at line 0, then each "##" and "###" outside code.
/// @param lines The guide's lines.
/// @return The headings.
std::vector<Heading> headings(const std::vector<std::string>& lines) {
	std::vector<Heading> starts{{0, 1, "introduction"}};
	bool fence = false;
	for(std::size_t i = 0; i < lines.size(); ++i) {
		fence = fence != lines[i].starts_with("```");
		if(!fence && lines[i].starts_with("## ")) starts.push_back({i, 2, stripped(lines[i].substr(3))});
		else if(!fence && lines[i].starts_with("### ")) starts.push_back({i, 3, stripped(lines[i].substr(4))});
	}
	return starts;
}

/// Where a topic ends: at the next heading of its level or above (the introduction at the first heading).
/// @param lines The guide's lines.
/// @param starts The headings.
/// @param n The topic.
/// @return The line after its last.
std::size_t sectionEnd(const std::vector<std::string>& lines, const std::vector<Heading>& starts, std::size_t n) {
	if(starts[n].level == 1) return starts.size() > 1 ? starts[1].line : lines.size(); // the introduction
	const auto next = std::find_if(starts.begin() + static_cast<std::ptrdiff_t>(n) + 1, starts.end(),
	                               [&](const Heading& other) { return other.level <= starts[n].level; });
	return next == starts.end() ? lines.size() : next->line;
}

/// The text of a topic: down to the next heading of its level or above, its "###" ones only named when they
/// would make a "##" topic longer than guideTopic.
/// @param lines The guide's lines.
/// @param starts The headings.
/// @param n The topic.
/// @return The text.
std::string section(const std::vector<std::string>& lines, const std::vector<Heading>& starts, std::size_t n) {
	const Heading& start = starts[n];
	const std::size_t end = sectionEnd(lines, starts, n);
	std::string part = stripped(joined(lines, start.line, end));
	std::vector<const Heading*> inner;
	for(std::size_t i = n + 1; i < starts.size() && starts[i].line < end; ++i)
		if(starts[i].level == start.level + 1) inner.push_back(&starts[i]);
	if(start.level != 2 || inner.empty() || characters(part) <= guideTopic) return part;
	part = stripped(joined(lines, start.line, inner.front()->line)) + "\n\nMore in the topics: ";
	for(std::size_t i = 0; i < inner.size(); ++i) part += (i ? ", " : "") + unquoted(inner[i]->title);
	return part + ".";
}

/// One topic of the guide, or one page of a long one.
struct Page {
	std::string title; ///< Its title: the heading's, then "title (2)" and on.
	std::string text;  ///< Its text.
};

/// The characters of lines joined with new lines.
/// @param lines The lines.
/// @return Their count.
std::size_t joinedCharacters(const std::vector<std::string>& lines) {
	std::size_t total = lines.empty() ? 0 : lines.size() - 1;
	for(const std::string& line : lines) total += characters(line);
	return total;
}

/// A long topic's lines as pages of at most guideTopic - 80 characters, split between lines, as the MCP
/// server's pages(): a page that starts inside a table repeats its header, and one inside a code block closes it and
/// the next opens it again.
/// @param part The topic's text.
/// @return The pages' lines.
std::vector<std::vector<std::string>> splitPages(const std::string& part) {
	std::vector<std::vector<std::string>> result;
	std::vector<std::string> page;
	std::vector<std::string> header;
	bool fence = false;
	std::size_t size = 0;                         // the page's characters, joined
	constexpr std::size_t room = guideTopic - 80; // for the line naming the next page, and a code block closed
	for(const std::string& line : splitLines(part)) {
		if(!page.empty() && size + 1 + characters(line) > room) {
			if(fence) page.emplace_back("```");
			result.push_back(std::move(page));
			page = fence                   ? std::vector<std::string>{"```"}
			       : line.starts_with('|') ? header
			                               : std::vector<std::string>{};
			size = joinedCharacters(page);
		}
		size += (page.empty() ? 0 : 1) + characters(line);
		page.push_back(line);
		fence = fence != line.starts_with("```");
		if(line.starts_with("|---"))
			header.assign(page.end() - static_cast<std::ptrdiff_t>(std::min<std::size_t>(2, page.size())), page.end());
		else if(!line.starts_with('|')) header.clear();
	}
	result.push_back(std::move(page));
	return result;
}

/// A topic as pages of at most guideTopic characters (splitPages()): the first keeps the title, the next ones
/// are "title (2)" and on, each but the last naming the next.
/// @param title The topic's title.
/// @param part Its text.
/// @return The pages.
std::vector<Page> pages(const std::string& title, const std::string& part) {
	if(characters(part) <= guideTopic) return {{title, part}};
	const std::vector<std::vector<std::string>> split = splitPages(part);
	std::vector<Page> named;
	named.reserve(split.size());
	for(std::size_t n = 0; n < split.size(); ++n)
		named.push_back(
		    {n == 0 ? title : title + " (" + std::to_string(n + 1) + ")", joined(split[n], 0, split[n].size())});
	for(std::size_t n = 0; n + 1 < named.size(); ++n)
		named[n].text += "\n\nContinued in the topic \"" + named[n + 1].title + "\".";
	return named;
}

/// The guide as its topics: the introduction ("introduction") and each "##" and "###" heading, a long one
/// in pages().
/// @param guide The guide's text.
/// @return The topics.
std::vector<Page> guideSections(const std::string& guide) {
	const std::vector<std::string> lines = splitLines(guide);
	const std::vector<Heading> starts = headings(lines);
	std::vector<Page> found;
	for(std::size_t n = 0; n < starts.size(); ++n)
		std::ranges::move(pages(unquoted(starts[n].title), section(lines, starts, n)), std::back_inserter(found));
	return found;
}

/// The outline map's first line: fixed text and numbers only, saying how to read it and go further.
/// @param depth The depth it shows.
/// @param deepest The deepest level of the screen.
/// @param nodes How many nodes it has.
/// @param folded Whether the components are on one line.
/// @return It.
std::string mapFirstLine(std::size_t depth, std::size_t deepest, std::size_t nodes, bool folded) {
	return "outline to depth " + std::to_string(depth) + " of " + std::to_string(deepest) + ", a large screen (" +
	       std::to_string(nodes) +
	       " nodes): +N is how many nodes a line hides; outline=true with at=\"<address>\" gives one part whole, "
	       "depth=<n> goes deeper" +
	       (folded ? "; a component of the components line: at=\"/components/<name>/node\"" : "");
}

/// Adds the lines of every tree of a forest down to a depth; folded, the components' trees as one line.
/// @param forest The trees.
/// @param depth The depth.
/// @param folded Whether the components go on one line (componentsLine()).
/// @param lines Where they go.
void addForestLines(const Forest& forest, std::size_t depth, bool folded, std::vector<std::string>& lines) {
	for(const auto& [pointer, entries] : forest)
		if(!folded || !pointer.starts_with("/components/")) addTreeLines(entries, static_cast<int>(depth), lines);
	if(!folded) return;
	if(std::string components = componentsLine(forest); !components.empty()) lines.push_back(std::move(components));
}

/// Page titles after the first, as a list: "a, b, c".
/// @param pages The pages.
/// @return Their titles, from the second.
std::string titlesAfterFirst(const std::vector<const Page*>& pages) {
	std::string out;
	for(std::size_t i = 1; i < pages.size(); ++i) out += (i > 1 ? ", " : "") + pages[i]->title;
	return out;
}

/// The topics a wanted title names: those it is (any case), else those holding it.
/// @param sections The guide's topics.
/// @param wanted The title, lower case and without backticks.
/// @return The topics.
std::vector<const Page*> matchingPages(const std::vector<Page>& sections, const std::string& wanted) {
	std::vector<const Page*> matches;
	for(const Page& page : sections)
		if(lower(page.title) == wanted) matches.push_back(&page);
	if(matches.empty())
		for(const Page& page : sections)
			if(lower(page.title).contains(wanted)) matches.push_back(&page);
	return matches;
}

} // namespace

std::string compact(const json& value) { return value.dump(-1, ' ', false, json::error_handler_t::replace); }

std::string outline(const json& document, const std::string& at, int depth, const json& collections,
                    const std::string& form) {
	const json& styles = stylesOf(document);
	std::vector<std::pair<std::string, const json*>> starts;
	if(!at.empty()) {
		std::string pointer = formTree(resolve(document, at));
		const json& start = valueAt(document, pointer, at);
		starts.emplace_back(std::move(pointer), &start);
	} else starts = trees(document);
	const CollectionNotes notes(starts, collections);
	Forest forest;
	for(const auto& [pointer, start] : starts)
		forest.emplace_back(pointer, treeEntries(*start, pointer, styles, notes));
	std::vector<std::string> lines;
	if(at.empty()) { // what a revision changes, then the collections no line carries, before what it builds
		lines = headerLines(document, notes, form);
		std::ranges::copy(notes.header(printedAddresses(document, forest, depth, true)), std::back_inserter(lines));
	}
	for(const auto& [pointer, entries] : forest) addTreeLines(entries, depth, lines);
	return textOf(lines);
}

std::string outlineMap(const json& document, std::size_t most, const json& collections, const std::string& form) {
	std::string whole = outline(document, {}, -1, collections, form);
	if(characters(whole) <= most + 1) return whole; // its last new line isn't counted
	const json& styles = stylesOf(document);
	const std::vector<std::pair<std::string, const json*>> starts = trees(document);
	const CollectionNotes notes(starts, collections);
	Forest forest;
	std::size_t nodes = 0;
	std::size_t deepest = 0;
	for(const auto& [pointer, start] : starts) {
		forest.emplace_back(pointer, treeEntries(*start, pointer, styles, notes));
		nodes += forest.back().second.size();
		for(const Entry& entry : forest.back().second) deepest = std::max(deepest, entry.level);
	}
	const std::vector<std::string> head = mapHeaderLines(document, notes, form);
	const auto mapped = [&](std::size_t depth, bool folded) {
		std::vector<std::string> lines{mapFirstLine(depth, deepest, nodes, folded)};
		lines.insert(lines.end(), head.begin(), head.end());
		std::ranges::copy(notes.header(printedAddresses(document, forest, static_cast<int>(depth), !folded), true),
		                  std::back_inserter(lines));
		addForestLines(forest, depth, folded, lines);
		return textOf(lines);
	};
	for(std::size_t depth = deepest > 1 ? deepest - 1 : 0; depth > 0; --depth)
		if(std::string text = mapped(depth, false); characters(text) <= most + 1) return text;
	const std::string folded = mapped(0, true);
	const std::string unfolded = mapped(0, false);
	return characters(folded) <= characters(unfolded) ? folded : unfolded;
}

json pruned(const json& node, const std::string& address, int depth) {
	if(!node.is_object() || !node.contains("children") || !node["children"].is_array()) return node;
	json copy = node;
	json children = json::array();
	for(std::size_t i = 0; i < node["children"].size(); ++i) {
		const json& child = node["children"][i];
		const bool named = child.is_object() && child.contains("id") && child["id"].is_string() &&
		                   !child["id"].get_ref<const std::string&>().empty();
		const std::string pointer = address + "/children/" + std::to_string(i);
		const std::string at = named ? idAddress(pointer, child["id"].get<std::string>()) : pointer;
		children.push_back(depth <= 0 ? json(at) : pruned(child, at, depth - 1));
	}
	copy["children"] = children;
	return copy;
}

Place locate(const json& document, const std::string& at) {
	std::string pointer = resolve(document, at);
	const json& value = valueAt(document, pointer, at);
	return {.pointer = std::move(pointer), .value = &value};
}

json nodeAt(const json& document, const std::string& at, int depth) {
	const Place place = locate(document, at);
	return depth < 0 ? *place.value : pruned(*place.value, at.starts_with('#') ? at : place.pointer, depth);
}

json changesSince(const json& seen, const json& document) {
	json changes = json::array();
	addChanges(seen, document, "", changes);
	for(json& change : changes) {
		const std::string path = change["path"].get<std::string>();
		for(const std::string_view section : {"/root", "/screens", "/templates", "/components"})
			if(path.starts_with(section)) change["path"] = fromNearestId(change["op"] == "remove" ? seen : document, path);
	}
	return changes;
}

std::string findNodes(const json& document, const std::string& type, const std::string& text,
                      const std::string& property, const json& value, int limit) {
	const json& styles = stylesOf(document);
	const std::string needle = lower(text);
	std::vector<std::string> found;
	for(const auto& [pointer, start] : trees(document))
		walk(*start, pointer, 0, "", [&](const Visit& visit) {
			const json& node = *visit.node;
			if(!matchesType(node, type, styles) || !matchesText(node, needle) ||
			   !matchesProperty(node, property, value))
				return;
			std::string line = trimmedEnd(visit.address + " " + summary(node, visit.address, styles));
			if(!visit.parent.empty()) line += " in " + visit.parent;
			found.push_back(line);
		});
	if(property.empty() && (!type.empty() || !text.empty())) // a program's definitions, by form and by text
		std::ranges::move(matchingDefinitions(document, type, needle), std::back_inserter(found));
	return foundLines(found, limit);
}

std::optional<std::string> formatGuide(const std::string& guide, const std::string& topic) {
	if(lower(stripped(topic)) == "all") return guide;
	const std::string wanted = unquoted(lower(stripped(topic)));
	const std::vector<Page> sections = guideSections(guide);
	if(topic.empty()) {
		std::vector<const Page*> all;
		all.reserve(sections.size());
		for(const Page& page : sections) all.push_back(&page);
		return sections.front().text + "\n\nTopics (pass one as `topic`, or \"all\" for the whole guide): " +
		       titlesAfterFirst(all) + ".";
	}
	const std::vector<const Page*> matches = matchingPages(sections, wanted);
	if(matches.empty()) return std::nullopt;
	if(matches.size() == 1) return matches.front()->text;
	return matches.front()->text + "\n\n(Also matching: " + titlesAfterFirst(matches) + ".)";
}

std::string readFormatGuide(const std::filesystem::path& folder) {
	for(const std::filesystem::path& file : {folder / "SCREEN_FORMAT.md", folder.parent_path() / "SCREEN_FORMAT.md"}) {
		std::error_code error;
		const std::uintmax_t size = std::filesystem::file_size(file, error);
		std::ifstream in(file, std::ios::binary);
		if(error || !in) continue;
		std::string text(static_cast<std::size_t>(size), '\0'); // read once into its own size
		in.read(text.data(), static_cast<std::streamsize>(size));
		text.resize(static_cast<std::size_t>(in.gcount()));
		return text;
	}
	return "";
}

} // namespace affresco::mcp
