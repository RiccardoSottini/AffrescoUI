/// @file
/// The program's half of Sculpt's edits (SculptProgram.hpp). A part is found by its id's origin (lisp::nodeOrigins()),
/// its form edited in its definition's text (lisp/Edit.hpp), and the new section re-built: the gesture lands only if
/// the tree it builds is the one the same gesture gives the tree as built, so a form a macro rewrites, or one built
/// twice, is asked about instead of guessed.

#include "SculptProgram.hpp"

#include <affresco/lisp/Document.hpp>
#include <affresco/lisp/Edit.hpp>

#include <algorithm>
#include <cctype>
#include <exception>
#include <map>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <variant>
#include <vector>

namespace affresco::format {

namespace {

/// Where a program writes a part's form.
struct Written {
	std::string file{};               ///< The file, as the program calls it.
	std::string definition{};         ///< The entry's name.
	const std::string* text{};        ///< The definition's text.
	lisp::TextPlace place{};          ///< Where the form starts in that text: its '('.
	std::optional<std::string> why{}; ///< When the program doesn't write it so: why, a phrase for the request.
};

/// A definition's address in the versioned document, as a JSON Pointer.
/// @param file The file, as the program calls it.
/// @param definition The entry's name.
/// @return `/program/<file>/<definition>`, each token escaped.
std::string entryPointer(const std::string& file, const std::string& definition) {
	return (json::json_pointer("/program") / file / definition).to_string();
}

/// Finds where a program writes a part's form.
/// @param source The document as versioned, with its `program` section.
/// @param part The part.
/// @return Where, or why not.
Written writtenAt(const json& source, const Part& part) {
	const std::string id = part.node->value("id", std::string());
	if(id.empty()) return {.why = "with no id of its own"};
	const std::shared_ptr<const lisp::NodeOrigins> origins = lisp::nodeOrigins(source.at("program"));
	const auto origin = origins ? origins->find(id) : lisp::NodeOrigins::const_iterator();
	if(!origins || origin == origins->end()) return {.why = "made by a map or a function"};
	if(origin->second.id != lisp::NodeOrigin::Id::Form)
		return {.why = origin->second.id == lisp::NodeOrigin::Id::Call ? "made by a view's call" : "its id worked out"};
	const json& program = source.at("program");
	const auto file = program.find(origin->second.file);
	if(file == program.end() || !file->is_object()) return {.why = "not in the program"};
	const auto text = file->find(origin->second.definition); // into the source itself: the plan reads it later
	if(text == file->end() || !text->is_string()) return {.why = "not in the program"};
	return {.file = origin->second.file,
	        .definition = origin->second.definition,
	        .text = &text->get_ref<const std::string&>(),
	        .place = {origin->second.line, origin->second.column}};
}

/// Where a place is in a text, in bytes.
/// @param text The text.
/// @param place A line from 1 and a column from 1, in characters.
/// @return The offset, or std::nullopt past the text's end.
std::optional<std::size_t> offsetOf(std::string_view text, lisp::TextPlace place) {
	std::size_t line = 1;
	std::size_t column = 1;
	for(std::size_t at = 0; at < text.size(); ++at) {
		if(line == place.line && column == place.column) return at;
		if((static_cast<unsigned char>(text[at]) & 0xC0U) == 0x80U) continue; // inside a character
		if(text[at] == '\n') {
			++line;
			column = 1;
		} else {
			++column;
		}
	}
	return std::nullopt;
}

/// The place of an offset in a text.
/// @param text The text.
/// @param offset The offset, at most the text's size.
/// @return Its line and column, from 1, in characters.
lisp::TextPlace placeOf(std::string_view text, std::size_t offset) {
	lisp::TextPlace place{};
	for(std::size_t at = 0; at < offset && at < text.size(); ++at) {
		if((static_cast<unsigned char>(text[at]) & 0xC0U) == 0x80U) continue;
		if(text[at] == '\n') {
			++place.line;
			place.column = 1;
		} else {
			++place.column;
		}
	}
	return place;
}

/// Where a comment or a string that starts at an offset ends: its last character, or the limit.
/// @param text The text.
/// @param at The ';' or '"' it starts with.
/// @param limit Where to stop looking.
/// @return The offset of its newline or closing '"', or of the limit.
std::size_t pastCommentOrString(std::string_view text, std::size_t at, std::size_t limit) {
	if(text[at] == ';') {
		while(at < limit && text[at] != '\n') ++at;
		return at;
	}
	for(++at; at < limit && text[at] != '"'; ++at)
		if(text[at] == '\\') ++at;
	return at;
}

/// The innermost list that holds an offset of a text: the '(' it opens with, past strings and comments.
/// @param text The text.
/// @param offset The offset.
/// @return The '(''s offset, or std::nullopt if the innermost bracket around it isn't a list's.
std::optional<std::size_t> enclosingList(std::string_view text, std::size_t offset) {
	std::vector<std::size_t> open;
	for(std::size_t at = 0; at < offset && at < text.size(); ++at) {
		const char c = text[at];
		if(c == ';' || c == '"') {
			at = pastCommentOrString(text, at, offset);
		} else if(c == '(' || c == '[' || c == '{') {
			open.push_back(at);
		} else if((c == ')' || c == ']' || c == '}') && !open.empty()) {
			open.pop_back();
		}
	}
	if(open.empty() || text[open.back()] != '(') return std::nullopt;
	return open.back();
}

/// A tree with every empty `children` taken out, which builds the same as none: a part moved out of a node leaves
/// the JSON plan an empty list where the program writes no children.
/// @param value The tree, changed.
void withoutEmptyChildren(nlohmann::json& value) {
	if(value.is_object())
		if(const auto children = value.find("children");
		   children != value.end() && children->is_array() && children->empty())
			value.erase(children);
	if(value.is_structured())
		for(nlohmann::json& item : value) withoutEmptyChildren(item); // an object's values, or an array's items
}

using Pointer = nlohmann::json::json_pointer; ///< A place in a tree.

/// The node a patch operation's path is in: the path itself for a node ("/layout/children/2"), else the node that
/// holds the key it names ("/layout/children/2/width" is in "/layout/children/2", "/layout/width" in "/layout").
/// @param path The path.
/// @return The node's place.
Pointer nodeOf(const Pointer& path) {
	Pointer node = path;
	while(!node.empty() && !node.parent_pointer().empty()) {
		if(node.parent_pointer().back() == "children") return node;
		node = node.parent_pointer();
	}
	return node;
}

/// A node's id, or "".
/// @param node The node.
/// @return Its id.
std::string idOf(const nlohmann::json& node) {
	const auto id = node.is_object() ? node.find("id") : node.end();
	return id != node.end() && id->is_string() ? id->get<std::string>() : std::string{};
}

/// Whether two nodes are one part: the same id, or for nodes without one, the same node.
/// @param a A node.
/// @param b Another.
/// @return true if so.
bool samePart(const nlohmann::json& a, const nlohmann::json& b) {
	const std::string id = idOf(a);
	return id.empty() ? a == b : idOf(b) == id;
}

/// Every other use of a node in a tree: each node of its id, or for a node without one, each the same as it.
/// @param tree The tree.
/// @param node The node.
/// @param at Its place, left out with everything in it or around it.
/// @param here Where the walk is.
/// @param found Gets each place, in the order a walk from the top meets them.
void usesOf(const nlohmann::json& tree, const nlohmann::json& node, const Pointer& at, const Pointer& here,
            std::vector<Pointer>& found) {
	if(!tree.is_structured()) return;
	const std::string where = here.to_string() + "/";
	const std::string own = at.to_string() + "/";
	if(where == own) return;
	if(!own.starts_with(where) && samePart(node, tree)) {
		found.push_back(here);
		return;
	}
	if(tree.is_object())
		for(const auto& [key, item] : tree.items()) usesOf(item, node, at, here / key, found);
	else
		for(std::size_t index = 0; index < tree.size(); ++index) usesOf(tree[index], node, at, here / index, found);
}

/// The place of the first node with an id in a tree.
/// @param tree The tree.
/// @param id The id.
/// @param here The tree's place.
/// @return Its place, or std::nullopt.
std::optional<Pointer> findId(const nlohmann::json& tree, const std::string& id, const Pointer& here) {
	if(idOf(tree) == id) return here;
	if(tree.is_object()) {
		for(const auto& [key, item] : tree.items())
			if(std::optional<Pointer> found = findId(item, id, here / key)) return found;
	} else if(tree.is_array()) {
		for(std::size_t index = 0; index < tree.size(); ++index)
			if(std::optional<Pointer> found = findId(tree[index], id, here / index)) return found;
	}
	return std::nullopt;
}

/// A child's index in its parent's `children`, from its place.
/// @param child The place ("/layout/children/2").
/// @return Its index.
std::size_t indexOf(const Pointer& child) { return static_cast<std::size_t>(std::stoul(child.back())); }

/// Moves another use of a moved node the way the JSON plan moves the node: out of where it is, and into the nearest
/// node of the new parent's id, before the first of the siblings after it there that this use has too (or last).
/// Leaves the tree as it is when there is no such parent.
/// @param use The use's place.
/// @param parent The new parent's place in @p tree, where the plan moved the node.
/// @param following The siblings after the node there.
/// @param tree The tree the plan gives, changed.
void moveUse(const Pointer& use, const Pointer& parent, const nlohmann::json& following, nlohmann::json& tree) {
	const std::string into = idOf(tree.at(parent));
	if(into.empty()) return;
	const nlohmann::json moved = tree.at(use);
	nlohmann::json changed = tree;
	changed.at(use.parent_pointer()).erase(indexOf(use));
	std::optional<Pointer> target{};
	for(Pointer around = use.parent_pointer().parent_pointer();
	    !target && !(parent.to_string() + "/").starts_with(around.to_string() + "/"); around = around.parent_pointer())
		target = findId(changed.at(around), into, around);
	if(!target) return;
	nlohmann::json& list = changed.at(*target)["children"];
	auto before = list.end();
	for(const nlohmann::json& sibling : following) {
		before = std::ranges::find_if(list, [&](const nlohmann::json& child) { return samePart(child, sibling); });
		if(before != list.end()) break;
	}
	list.insert(before, moved);
	tree = std::move(changed);
}

/// The siblings after a place in a tree's children, as they are there.
/// @param tree The tree.
/// @param place The place ("/layout/children/2").
/// @return Them, or none if the tree has no such parent.
nlohmann::json followingAt(const nlohmann::json& tree, const Pointer& place) {
	const Pointer parent = place.parent_pointer().parent_pointer();
	nlohmann::json following = nlohmann::json::array();
	if(!tree.contains(parent)) return following;
	const nlohmann::json& children = tree.at(parent).at("children");
	for(std::size_t index = indexOf(place) + 1; index < children.size(); ++index) following.push_back(children[index]);
	return following;
}

/// Does one of the JSON plan's operations, not a move, on another use of its node: the same change under that use's
/// place. Leaves the tree as it is when this use has no such key to change.
/// @param operation The operation.
/// @param use The use's place.
/// @param key What the operation's path names under its node ("/width"), or empty for the node itself.
/// @param tree The tree the plan gives, changed.
void changeUse(const nlohmann::json& operation, const Pointer& use, const std::string& key, nlohmann::json& tree) {
	nlohmann::json same = operation;
	same["path"] = use.to_string() + key;
	try {
		tree = tree.patch(nlohmann::json::array({same}));
	} catch(const std::exception&) {
		return; // this use has no such key to change: it stays
	}
}

/// The tree the JSON plan gives with the plan done on each other use of the nodes it changes too.
/// @param built The tree as built before the gesture.
/// @param expectedPatch The JSON plan's patch.
/// @param expected The tree the plan gives.
/// @return That tree, changed where it could be.
nlohmann::json everyUse(const nlohmann::json& built, const nlohmann::json& expectedPatch, nlohmann::json expected) {
	for(const nlohmann::json& operation : expectedPatch) {
		const std::string op = operation.at("op").get<std::string>();
		const Pointer path(operation.at("path").get<std::string>());
		const Pointer node = op == "move" ? Pointer(operation.at("from").get<std::string>()) : nodeOf(path);
		const std::string key = op == "move" ? "" : path.to_string().substr(node.to_string().size());
		if(node.empty() || (key.empty() && op != "remove" && op != "move") || !built.contains(node)) continue;
		std::vector<Pointer> uses;
		usesOf(built, built.at(node), node, Pointer(), uses);
		const Pointer parent = path.parent_pointer().parent_pointer();
		const nlohmann::json following = op == "move" ? followingAt(expected, path) : nlohmann::json::array();
		for(const Pointer& use : std::views::reverse(uses)) { // later ones first: changing one moves none still to do
			if(!expected.contains(use)) continue;
			if(op != "move") changeUse(operation, use, key, expected);
			else if(expected.contains(parent)) moveUse(use, parent, following, expected);
		}
	}
	return expected;
}

/// The expected tree with each of the document's forms taken as the program builds it, when that is the form with
/// the gesture done on each other use of the part in it too: a definition written once and used in two forms (a
/// layout and its compact form) changes in both, which the JSON plan, for one place, can't say.
/// @param built The tree as built before the gesture.
/// @param expectedPatch The JSON plan's patch.
/// @param expected The tree the JSON plan gives, changed.
/// @param rebuilt The tree the edited program builds.
void withOtherUses(const nlohmann::json& built, const nlohmann::json& expectedPatch, nlohmann::json& expected,
                   const nlohmann::json& rebuilt) {
	const nlohmann::json candidate = everyUse(built, expectedPatch, expected);
	std::vector<Pointer> forms;
	for(const auto& [key, value] : candidate.items())
		if(key != "forms" || !value.is_object()) forms.emplace_back("/" + key);
		else
			for(const auto& [name, form] : value.items()) forms.push_back(Pointer("/forms") / name);
	for(const Pointer& form : forms)
		if(rebuilt.contains(form) && rebuilt.at(form) == candidate.at(form)) expected[form] = candidate.at(form);
}

/// Whether each change a patch makes is one the plan makes too: the same key set to the same value, or taken off.
/// @param changes The patch, from json::diff().
/// @param plan The plan's patch.
/// @return true if so.
bool sameChanges(const json& changes, const json& plan) {
	const auto key = [](const json& op) { return json::json_pointer(op.at("path").get<std::string>()).back(); };
	return std::ranges::all_of(changes, [&](const json& change) {
		return std::ranges::any_of(plan, [&](const json& planned) {
			return key(change) == key(planned) && change.value("op", "") == planned.value("op", "") &&
			       change.value("value", json()) == planned.value("value", json());
		});
	});
}

/// Why the program's section, with a patch, doesn't build the tree the same gesture gives the tree as built.
/// @param documents The document.
/// @param programPatch The patch on the versioned document.
/// @param expectedPatch The JSON plan's patch, on the document as built.
/// @return "" if it does; else why, a phrase for the request: either doesn't apply or build, or the trees differ.
/// The program's texts are left out, and members are compared in any order: a new state value may come in another
/// place of its section, and an empty `children` builds the same as none. A form (`forms`) built from the same
/// definition may change as the part does: the gesture done on each other use of the part there, or the same keys to
/// the same values.
std::string buildsOtherwise(const SculptDocuments& documents, const json& programPatch, const json& expectedPatch) {
	constexpr std::string_view otherwise = "the program builds something else from the edited text";
	try {
		const nlohmann::json built = lisp::buildDocument(*documents.source);
		nlohmann::json expected = built.patch(expectedPatch);
		nlohmann::json rebuilt = lisp::buildDocument(documents.source->patch(programPatch));
		expected.erase("program"); // the texts, which differ by the edit itself: what they build is compared
		rebuilt.erase("program");
		withoutEmptyChildren(expected);
		withoutEmptyChildren(rebuilt);
		if(rebuilt == expected) return "";
		nlohmann::json before = built;
		before.erase("program");
		withoutEmptyChildren(before);
		withOtherUses(before, expectedPatch, expected, rebuilt);
		if(rebuilt == expected) return "";
		const json expectedForms = expected.value("forms", json::object());
		const json rebuiltForms = rebuilt.value("forms", json::object());
		expected.erase("forms");
		rebuilt.erase("forms");
		if(rebuilt == expected)
			return sameChanges(json::diff(expectedForms, rebuiltForms), expectedPatch) ? "" : std::string(otherwise);
		before.erase("forms");
		return rebuilt == before ? "a form writes the same id in another place, and the edit took that one"
		                         : std::string(otherwise);
	} catch(const std::exception&) { // the new text doesn't build, or the patch doesn't apply: ask, never land
		return std::string(otherwise);
	}
}

/// One keyword edit of a part's form.
struct KeywordEdit {
	Written at{};        ///< The form.
	std::string key{};   ///< The keyword, without ':'.
	std::string value{}; ///< Its value's text, or "" to remove it.
};

/// Edits forms' keywords, each definition's from its last form to its first, so that an edit never moves a form
/// still to edit.
/// @param edits The edits.
/// @param texts Gets each definition's new text, by file and definition.
/// @return Why one can't be made, or "".
std::string editKeywords(std::vector<KeywordEdit> edits,
                         std::map<std::pair<std::string, std::string>, std::string>& texts) {
	std::ranges::sort(edits, [](const KeywordEdit& a, const KeywordEdit& b) {
		return std::tie(a.at.file, a.at.definition, b.at.place.line, b.at.place.column) <
		       std::tie(b.at.file, b.at.definition, a.at.place.line, a.at.place.column);
	});
	for(const KeywordEdit& edit : edits) {
		const auto entry = std::make_pair(edit.at.file, edit.at.definition);
		const std::string& text = texts.contains(entry) ? texts.at(entry) : *edit.at.text;
		lisp::TextEdit made = edit.value.empty() ? lisp::removeKeyword(text, edit.at.place, edit.key)
		                                         : lisp::setKeyword(text, edit.at.place, edit.key, edit.value);
		if(!made.made()) return made.refusal;
		texts[entry] = std::move(made.text);
	}
	return {};
}

} // namespace

SculptPlan askInstead(const SculptPlan& asJson, std::vector<std::string> parts, const std::string& why) {
	std::string request = asJson.text;
	if(!request.empty()) request[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(request[0])));
	return {.step = SculptStep::Ask,
	        .text = request + " (the program can't take it as written: " + why + ")",
	        .parts = std::move(parts)};
}

SculptPlan landed(const SculptDocuments& documents,
                  const std::map<std::pair<std::string, std::string>, std::string>& texts, SculptPlan asJson,
                  std::vector<std::string> parts) {
	json patch = json::array();
	for(const auto& [entry, text] : texts)
		patch.push_back({{"op", "replace"}, {"path", entryPointer(entry.first, entry.second)}, {"value", text}});
	if(const std::string why = buildsOtherwise(documents, patch, asJson.patch); !why.empty())
		return askInstead(asJson, std::move(parts), why);
	asJson.patch = std::move(patch);
	return asJson;
}

std::optional<std::string> findForm(const json& source, const Part& part) { return writtenAt(source, part).why; }

SculptPlan programTuck(const SculptDocuments& documents, const std::vector<const Part*>& parts, bool tucked,
                       SculptPlan asJson) {
	std::vector<KeywordValue> values;
	values.reserve(parts.size());
	for(const Part* part : parts) values.push_back({.part = part, .value = tucked ? "true" : ""});
	return programKeyword(documents, values, "tucked", std::move(asJson));
}

SculptPlan programKeyword(const SculptDocuments& documents, const std::vector<KeywordValue>& values,
                          const std::string& key, SculptPlan asJson) {
	std::vector<std::string> addresses;
	std::vector<KeywordEdit> edits;
	for(const KeywordValue& value : values) {
		addresses.push_back(value.part->address);
		Written written = writtenAt(*documents.source, *value.part);
		if(written.why) return askInstead(asJson, {value.part->address}, *written.why);
		edits.push_back({.at = std::move(written), .key = value.key.empty() ? key : value.key, .value = value.value});
	}
	std::map<std::pair<std::string, std::string>, std::string> texts;
	if(const std::string why = editKeywords(std::move(edits), texts); !why.empty())
		return askInstead(asJson, std::move(addresses), why);
	return landed(documents, texts, std::move(asJson), std::move(addresses));
}

WrittenValue keywordText(const json& source, const Part& part, std::string_view key) {
	const Written written = writtenAt(source, part);
	if(written.why) return {.why = written.why};
	const std::string_view text = *written.text;
	const std::optional<std::size_t> open = offsetOf(text, written.place);
	if(!open || text[*open] != '(') return {.why = "not written as a form"};
	const auto spaced = [&text](std::size_t at) {
		while(at < text.size() && (std::isspace(static_cast<unsigned char>(text[at])) != 0 || text[at] == ',')) ++at;
		return at;
	};
	// The form's own items, each read whole: a keyword among them that is the key gives the next item's text
	for(std::size_t at = spaced(*open + 1); at < text.size() && text[at] != ')'; at = spaced(at)) {
		if(text[at] == ';') {
			at = pastCommentOrString(text, at, text.size());
			continue;
		}
		const std::optional<std::size_t> end = formEnd(text, at);
		if(!end) return {.why = "not written as a form"};
		const std::string_view item = text.substr(at, *end - at);
		at = *end;
		if(!item.starts_with(':') || item.substr(1) != key) continue;
		const std::size_t start = spaced(at);
		const std::optional<std::size_t> valueEnd = start < text.size() ? formEnd(text, start) : std::nullopt;
		if(!valueEnd) return {.why = "its :" + std::string(key) + " isn't written whole"};
		return {.text = std::string(text.substr(start, *valueEnd - start))};
	}
	return {};
}

namespace {

/// Whether a character opens a form: '(', '[' or '{'.
/// @param c The character.
/// @return true if so.
bool opensForm(char c) { return c == '(' || c == '[' || c == '{'; }

/// Whether a character closes a form: ')', ']' or '}'.
/// @param c The character.
/// @return true if so.
bool closesForm(char c) { return c == ')' || c == ']' || c == '}'; }

/// Past a form's prefixes ('~', '@', a quote, a backquote, '#' before a bracket or a string): the form is what
/// follows them.
/// @param text The text.
/// @param at Where the form starts.
/// @return Where what they prefix starts.
std::size_t pastPrefixes(std::string_view text, std::size_t at) {
	for(; at < text.size(); ++at) {
		const char c = text[at];
		const bool dispatch = c == '#' && at + 1 < text.size() && (opensForm(text[at + 1]) || text[at + 1] == '"');
		if(c != '~' && c != '@' && c != '\'' && c != '`' && !dispatch) break;
	}
	return at;
}

/// The end of a word: up to a space, a comma, a bracket, a string or a comment.
/// @param text The text.
/// @param at Where the word starts.
/// @return Just past it, or std::nullopt if no word starts there.
std::optional<std::size_t> wordEnd(std::string_view text, std::size_t at) {
	const auto ends = [](char c) {
		return std::isspace(static_cast<unsigned char>(c)) != 0 || c == ',' || opensForm(c) || closesForm(c) ||
		       c == '"' || c == ';';
	};
	std::size_t end = at;
	while(end < text.size() && !ends(text[end])) ++end;
	return end > at ? std::optional<std::size_t>(end) : std::nullopt;
}

/// Where the line that holds an offset starts.
/// @param text The text.
/// @param at The offset.
/// @return The offset just past the newline before it, or 0.
std::size_t lineStart(std::string_view text, std::size_t at) {
	const std::size_t newline = text.rfind('\n', at == 0 ? 0 : at - 1);
	return at == 0 || newline == std::string_view::npos ? 0 : newline + 1;
}

/// Whether a stretch of a text is only spaces and tabs.
/// @param text The text.
/// @param from Where it starts.
/// @param to Where it ends.
/// @return true if so (an empty stretch is).
bool blank(std::string_view text, std::size_t from, std::size_t to) {
	return std::ranges::all_of(text.substr(from, to - from), [](char c) { return c == ' ' || c == '\t'; });
}

/// A child form's text, cut out of its parent's (cutChild()).
struct Cut {
	std::size_t from = 0;   ///< Where the cut starts in the text.
	std::size_t to = 0;     ///< Where it ends.
	std::string form{};     ///< The form's own text, its prefixes included.
	std::size_t column = 0; ///< The column, from 0 in bytes, its first line starts at.
};

/// What deleting a child form takes from a text: its line, when it is alone on it; the line's end before it, when it
/// ends one; else the form and the spaces before it, so the layout around it is kept.
/// @param text The text.
/// @param at Where the form starts: its prefixes, or its '('.
/// @return The cut, or std::nullopt if the form doesn't end in the text.
std::optional<Cut> cutChild(std::string_view text, std::size_t at) {
	const std::optional<std::size_t> end = formEnd(text, at);
	if(!end) return std::nullopt;
	const std::size_t start = lineStart(text, at);
	Cut cut{.from = at, .to = *end, .form = std::string(text.substr(at, *end - at)), .column = at - start};
	const std::size_t newline = std::min(text.find('\n', *end), text.size());
	if(blank(text, start, at) && start > 0) {
		if(blank(text, *end, newline)) { // alone on its line: the line goes
			cut.from = start - 1;
			cut.to = newline;
		} else { // its parent closes after it on its line: it goes with the line's end before it
			cut.from = start - 1;
		}
	} else {
		while(cut.from > 0 && (text[cut.from - 1] == ' ' || text[cut.from - 1] == '\t')) --cut.from;
	}
	return cut;
}

/// A form's text moved to another column: each line after its first moves as far as its first does.
/// @param form The form's text.
/// @param from The column its first line was at.
/// @param to The column it goes to.
/// @return The text.
std::string reindented(std::string_view form, std::size_t from, std::size_t to) {
	std::string out;
	for(std::size_t at = 0; at < form.size(); ++at) {
		out.push_back(form[at]);
		if(form[at] != '\n') continue;
		std::size_t spaces = 0;
		while(at + 1 + spaces < form.size() && form[at + 1 + spaces] == ' ') ++spaces;
		const std::size_t kept = to >= from ? spaces + (to - from) : spaces - std::min(spaces, from - to);
		out.append(kept, ' ');
		at += spaces;
	}
	return out;
}

/// Where a form goes among a node form's children, and the text it is written with there.
struct Insertion {
	std::size_t at = 0; ///< The offset it goes at.
	std::string text{}; ///< What is written there: the form, laid out as its new siblings are.
};

/// Where a child form goes among a node form's children, laid out as they are: on a line of its own at their
/// indentation when they are each on one, else on their line after a space.
/// @param text The text.
/// @param parent The node form's '('.
/// @param children Its children (lisp::childFormsOf()).
/// @param place Its place among them, at most their count.
/// @param form The form's text.
/// @param column The column its first line was at.
/// @return Where and what, or std::nullopt if a form doesn't end in the text.
std::optional<Insertion> insertionAt(std::string_view text, std::size_t parent,
                                     const std::vector<lisp::ChildForm>& children, std::size_t place,
                                     std::string_view form, std::size_t column) {
	const auto offset = [&text](const lisp::ChildForm& child) { return offsetOf(text, child.place); };
	if(place < children.size()) { // before the child at that place
		const std::optional<std::size_t> next = offset(children[place]);
		if(!next) return std::nullopt;
		const std::size_t start = lineStart(text, *next);
		if(!blank(text, start, *next)) return Insertion{*next, std::string(form) + " "};
		const std::string indent(text.substr(start, *next - start));
		return Insertion{*next, reindented(form, column, *next - start) + "\n" + indent};
	}
	if(!children.empty()) { // after the last
		const std::optional<std::size_t> last = offset(children.back());
		if(!last) return std::nullopt;
		const std::optional<std::size_t> end = formEnd(text, *last);
		if(!end) return std::nullopt;
		const std::size_t start = lineStart(text, *last);
		if(!blank(text, start, *last)) return Insertion{*end, " " + std::string(form)};
		const std::string indent(text.substr(start, *last - start));
		return Insertion{*end, "\n" + indent + reindented(form, column, *last - start)};
	}
	const std::optional<std::size_t> close = formEnd(text, parent); // the first: before the parent's ')'
	if(!close) return std::nullopt;
	const std::size_t start = lineStart(text, parent);
	std::size_t indent = 0;
	while(start + indent < parent && (text[start + indent] == ' ' || text[start + indent] == '\t')) ++indent;
	indent += 2;
	return Insertion{*close - 1, "\n" + std::string(indent, ' ') + reindented(form, column, indent)};
}

/// A text with a stretch cut out and another text written in, the two at offsets of the text as it was.
/// @param text The text.
/// @param cut The stretch cut out.
/// @param insertion What is written in, at an offset outside the cut.
/// @return The new text.
std::string spliced(std::string_view text, const Cut& cut, const Insertion& insertion) {
	std::string out;
	if(insertion.at >= cut.to) {
		out.append(text.substr(0, cut.from)).append(text.substr(cut.to, insertion.at - cut.to)).append(insertion.text);
		out.append(text.substr(insertion.at));
	} else {
		out.append(text.substr(0, insertion.at)).append(insertion.text);
		out.append(text.substr(insertion.at, cut.from - insertion.at)).append(text.substr(cut.to));
	}
	return out;
}

} // namespace

std::optional<std::size_t> formEnd(std::string_view text, std::size_t at) {
	at = pastPrefixes(text, at);
	if(at >= text.size()) return std::nullopt;
	if(text[at] == '"') {
		const std::size_t close = pastCommentOrString(text, at, text.size());
		return close < text.size() ? std::optional<std::size_t>(close + 1) : std::nullopt;
	}
	if(!opensForm(text[at])) return wordEnd(text, at);
	std::size_t depth = 0;
	for(; at < text.size(); ++at) {
		const char c = text[at];
		if(c == ';' || c == '"') {
			at = pastCommentOrString(text, at, text.size());
		} else if(opensForm(c)) {
			++depth;
		} else if(closesForm(c) && --depth == 0) {
			return at + 1;
		}
	}
	return std::nullopt;
}

namespace {

/// A node form and its child forms, in its definition's text.
struct Forms {
	Written written{};                       ///< The form.
	std::size_t open = 0;                    ///< Where it starts in the text: its '('.
	std::vector<lisp::ChildForm> children{}; ///< Its child forms.
	std::optional<std::string> why{};        ///< When they can't be told, or don't match its children as built: why.
};

/// A part's form and its children's, which must be as many as it has as built: each is then one of them, in order.
/// @param source The document as versioned, with its `program` section.
/// @param part The part.
/// @param built How many children it has as built.
/// @return The forms, or why not.
Forms formsOf(const json& source, const Part& part, std::size_t built) {
	Forms forms{.written = writtenAt(source, part)};
	if(forms.written.why) return {.why = forms.written.why};
	const std::optional<std::size_t> open = offsetOf(*forms.written.text, forms.written.place);
	if(!open) return {.why = "not in the program"};
	forms.open = *open;
	if(std::string why = lisp::childFormsOf(*forms.written.text, forms.written.place, forms.children); !why.empty())
		return {.why = std::move(why)};
	if(forms.children.size() != built) return {.why = "its children aren't all written out"};
	return forms;
}

/// A form written in a definition's text.
struct FormAt {
	std::string file{};        ///< The file, as the program calls it.
	std::string definition{};  ///< The entry's name.
	const std::string* text{}; ///< The definition's text.
	std::size_t at = 0;        ///< Where the form starts: its '~' or '('; std::string::npos for a bare name.
	std::size_t named = 0;     ///< Where its name is.
};

/// Whether a character ends a name in a program's text: a space or a closing bracket.
/// @param c The character.
/// @return true if so.
bool endsName(char c) { return c == ' ' || c == '\t' || c == '\n' || c == ')' || c == ']' || c == '}'; }

/// Whether a text names a definition, as a whole name, at a place.
/// @param text The text.
/// @param at The place.
/// @param name The definition's name.
/// @return true if so.
bool namesAt(const std::string& text, std::size_t at, const std::string& name) {
	if(text.compare(at, name.size(), name) != 0) return false;
	if(at > 0 && !endsName(text[at - 1]) && text[at - 1] != '(') return false;
	return at + name.size() >= text.size() || endsName(text[at + name.size()]);
}

/// Every place one definition's text names another, past comments and strings.
/// @param at The definition's text, file and name (its `at` and `named` unused).
/// @param name The other definition's name.
/// @param calls The places, added to.
void callsIn(const FormAt& at, const std::string& name, std::vector<FormAt>& calls) {
	const std::string& text = *at.text;
	for(std::size_t place = 0; place < text.size(); ++place) {
		if(text[place] == ';' || text[place] == '"') {
			place = pastCommentOrString(text, place, text.size());
			continue;
		}
		if(!namesAt(text, place, name)) continue;
		const bool called = place > 0 && text[place - 1] == '(';
		const bool spliced = called && place >= 2 && text[place - 2] == '~';
		FormAt call = at;
		call.at = spliced ? place - 2 : (called ? place - 1 : std::string::npos);
		call.named = place;
		calls.push_back(std::move(call));
		place += name.size();
	}
}

/// Every place the program names a definition: each call (`(name ...)`, `~(name ...)`) and each bare name.
/// @param program The `program` section.
/// @param name The definition's name.
/// @return Each, its head's own name among them.
std::vector<FormAt> callsOf(const json& program, const std::string& name) {
	std::vector<FormAt> calls;
	for(const auto& [file, definitions] : program.items()) {
		if(!definitions.is_object()) continue;
		for(const auto& [definition, value] : definitions.items())
			if(value.is_string())
				callsIn({.file = file, .definition = definition, .text = &value.get_ref<const std::string&>()}, name,
				        calls);
	}
	return calls;
}

/// The call that stands for a part when the part is all a definition makes: the one call of it, cut or moved.
/// @param program The `program` section.
/// @param written Where the part's form is written.
/// @return The call, or why there is none to cut.
std::variant<FormAt, std::string> soleCall(const json& program, const Written& written) {
	const std::vector<FormAt> calls = callsOf(program, written.definition);
	// The definition's head names it too: `(defview name`, the call at the definition's own start.
	std::vector<FormAt> uses;
	for(const FormAt& call : calls)
		if(call.file != written.file || call.definition != written.definition ||
		   call.named != call.text->find(written.definition))
			uses.push_back(call);
	if(uses.size() == 1U && uses.front().at != std::string::npos) return uses.front();
	return "it is all that `" + written.definition + "` makes, which " +
	       (uses.empty() ? std::string("nothing calls") : "is named " + std::to_string(uses.size()) + " times") +
	       ": change it where it is used";
}

/// A part's own form and its parent's children, when they match its siblings as built.
/// @param source The document as versioned, with its `program` section.
/// @param part The part, among its siblings.
/// @param start Set to where the part's form starts in its definition's text.
/// @return The parent's forms, or why not.
Forms parentFormsOf(const json& source, const Part& part, std::size_t& start) {
	Written written = writtenAt(source, part);
	if(written.why) return {.why = written.why};
	std::optional<std::size_t> at = offsetOf(*written.text, written.place);
	if(at && enclosingList(*written.text, *at) == written.text->find('(')) { // all its definition makes: its call moves
		std::variant<FormAt, std::string> call = soleCall(source.at("program"), written);
		if(const std::string* why = std::get_if<std::string>(&call)) return {.why = *why};
		const FormAt& form = std::get<FormAt>(call);
		written = {
		    .file = form.file, .definition = form.definition, .text = form.text, .place = placeOf(*form.text, form.at)};
		at = form.at;
	}
	if(!at) return {.why = "its parent is written in another definition"};
	const std::optional<std::size_t> parent = enclosingList(*written.text, *at);
	if(!parent) return {.why = "its parent is written in another definition"};
	start = *at;
	Forms forms{.written = written, .open = *parent};
	forms.written.place = placeOf(*written.text, *parent);
	if(std::string why = lisp::childFormsOf(*written.text, forms.written.place, forms.children); !why.empty())
		return {.why = std::move(why)};
	const bool aligned = forms.children.size() == part.siblings->size() && part.index < forms.children.size() &&
	                     forms.children[part.index].place.line == written.place.line &&
	                     forms.children[part.index].place.column == written.place.column;
	if(!aligned) return {.why = "its siblings aren't all written out"};
	return forms;
}

/// A definition's text, by its file and its name, as a plan writes them.
using Texts = std::map<std::pair<std::string, std::string>, std::string>;

} // namespace

SculptPlan programMove(const SculptDocuments& documents, const Part& part, std::size_t toIndex, SculptPlan asJson) {
	std::size_t start = 0;
	const Forms parent = parentFormsOf(*documents.source, part, start);
	if(parent.why) return askInstead(asJson, {part.address}, *parent.why);
	const std::string& text = *parent.written.text;
	const auto entry = std::make_pair(parent.written.file, parent.written.definition);
	if(std::ranges::all_of(parent.children, [](const lisp::ChildForm& child) { return child.literal; })) {
		lisp::TextEdit moved = lisp::reorderChild(text, parent.written.place, part.index, toIndex);
		if(!moved.made()) return askInstead(asJson, {part.address}, moved.refusal);
		return landed(documents, {{entry, std::move(moved.text)}}, std::move(asJson), {part.address});
	}
	// Among siblings a call or a map makes: the form is cut and written again at its place among the others
	std::vector<lisp::ChildForm> others = parent.children;
	others.erase(others.begin() + static_cast<std::ptrdiff_t>(part.index));
	const std::optional<Cut> cut = cutChild(text, start);
	if(!cut) return askInstead(asJson, {part.address}, "its form isn't written whole");
	const std::optional<Insertion> insertion = insertionAt(text, parent.open, others, toIndex, cut->form, cut->column);
	if(!insertion) return askInstead(asJson, {part.address}, "its form isn't written whole");
	return landed(documents, {{entry, spliced(text, *cut, *insertion)}}, std::move(asJson), {part.address});
}

SculptPlan programMoveInto(const SculptDocuments& documents, const Part& part, const Part& into, std::size_t toIndex,
                           SculptPlan asJson) {
	const Written written = writtenAt(*documents.source, part);
	if(written.why) return askInstead(asJson, {part.address}, *written.why);
	const std::size_t built = into.siblings ? into.siblings->size() : 0U;
	const Forms target = formsOf(*documents.source, into, built);
	if(target.why) return askInstead(asJson, {part.address, into.address}, "where it goes is " + *target.why);
	const std::optional<std::size_t> start = offsetOf(*written.text, written.place);
	const std::optional<Cut> cut = start ? cutChild(*written.text, *start) : std::nullopt;
	if(!cut) return askInstead(asJson, {part.address}, "its form isn't written whole");
	const std::string& text = *target.written.text;
	const std::optional<Insertion> insertion =
	    insertionAt(text, target.open, target.children, toIndex, cut->form, cut->column);
	if(!insertion) return askInstead(asJson, {part.address, into.address}, "where it goes isn't written whole");
	const auto from = std::make_pair(written.file, written.definition);
	const auto to = std::make_pair(target.written.file, target.written.definition);
	Texts texts;
	if(from == to) {
		if(insertion->at > cut->from && insertion->at < cut->to)
			return askInstead(asJson, {part.address, into.address}, "it would go inside itself");
		texts[to] = spliced(text, *cut, *insertion);
	} else {
		texts[from] = written.text->substr(0, cut->from) + written.text->substr(cut->to);
		texts[to] = text.substr(0, insertion->at) + insertion->text + text.substr(insertion->at);
	}
	return landed(documents, texts, std::move(asJson), {part.address, into.address});
}

SculptPlan programRemove(const SculptDocuments& documents, const std::vector<const Part*>& parts, SculptPlan asJson) {
	std::vector<std::string> addresses;
	std::map<std::pair<std::string, std::string>, std::vector<Cut>> cuts;
	std::map<std::pair<std::string, std::string>, const std::string*> originals;
	for(const Part* part : parts) {
		addresses.push_back(part->address);
		const Written written = writtenAt(*documents.source, *part);
		if(written.why) return askInstead(asJson, {part->address}, *written.why);
		const std::optional<std::size_t> start = offsetOf(*written.text, written.place);
		FormAt form{
		    .file = written.file, .definition = written.definition, .text = written.text, .at = start.value_or(0)};
		if(start && enclosingList(*written.text, *start) == written.text->find('(')) { // the definition's whole body
			std::variant<FormAt, std::string> call = soleCall(documents.source->at("program"), written);
			if(const std::string* why = std::get_if<std::string>(&call))
				return askInstead(asJson, {part->address}, *why);
			form = std::get<FormAt>(std::move(call));
		}
		std::optional<Cut> cut = start ? cutChild(*form.text, form.at) : std::nullopt;
		if(!cut) return askInstead(asJson, {part->address}, "its form isn't written whole");
		const auto entry = std::make_pair(form.file, form.definition);
		cuts[entry].push_back(std::move(*cut));
		originals[entry] = form.text;
	}
	Texts texts;
	for(auto& [entry, list] : cuts) { // from the last to the first, so that a cut never moves one still to make
		std::ranges::sort(list, [](const Cut& a, const Cut& b) { return a.from > b.from; });
		std::string text = *originals.at(entry);
		for(const Cut& cut : list) text.erase(cut.from, cut.to - cut.from);
		texts[entry] = std::move(text);
	}
	return landed(documents, texts, std::move(asJson), std::move(addresses));
}

} // namespace affresco::format
