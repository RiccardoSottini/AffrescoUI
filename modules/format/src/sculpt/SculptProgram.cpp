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
#include <string_view>
#include <tuple>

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
/// place of its section. A form (`forms`) built from the same definition may change as the part does: the same keys
/// to the same values.
std::string buildsOtherwise(const SculptDocuments& documents, const json& programPatch, const json& expectedPatch) {
	constexpr std::string_view otherwise = "the program builds something else from the edited text";
	try {
		const nlohmann::json built = lisp::buildDocument(*documents.source);
		nlohmann::json expected = built.patch(expectedPatch);
		nlohmann::json rebuilt = lisp::buildDocument(documents.source->patch(programPatch));
		expected.erase("program"); // the texts, which differ by the edit itself: what they build is compared
		rebuilt.erase("program");
		if(rebuilt == expected) return "";
		const json expectedForms = expected.value("forms", json::object());
		const json rebuiltForms = rebuilt.value("forms", json::object());
		expected.erase("forms");
		rebuilt.erase("forms");
		if(rebuilt == expected)
			return sameChanges(json::diff(expectedForms, rebuiltForms), expectedPatch) ? "" : std::string(otherwise);
		json before = built;
		before.erase("program");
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

SculptPlan programMove(const SculptDocuments& documents, const Part& part, std::size_t toIndex, SculptPlan asJson) {
	const Written written = writtenAt(*documents.source, part);
	if(written.why) return askInstead(asJson, {part.address}, *written.why);
	const std::string& text = *written.text;
	const std::optional<std::size_t> start = offsetOf(text, written.place);
	const std::optional<std::size_t> parent = start ? enclosingList(text, *start) : std::nullopt;
	if(!parent) return askInstead(asJson, {part.address}, "its parent is written in another definition");
	std::vector<lisp::ChildForm> children;
	const lisp::TextPlace parentPlace = placeOf(text, *parent);
	if(const std::string why = lisp::childFormsOf(text, parentPlace, children); !why.empty())
		return askInstead(asJson, {part.address}, why);
	const bool literal = std::ranges::all_of(children, [](const lisp::ChildForm& child) { return child.literal; });
	const bool aligned = children.size() == part.siblings->size() && part.index < children.size() &&
	                     children[part.index].place.line == written.place.line &&
	                     children[part.index].place.column == written.place.column;
	if(!literal || !aligned) return askInstead(asJson, {part.address}, "its siblings aren't all written out");
	lisp::TextEdit moved = lisp::reorderChild(text, parentPlace, part.index, toIndex);
	if(!moved.made()) return askInstead(asJson, {part.address}, moved.refusal);
	return landed(documents, {{{written.file, written.definition}, std::move(moved.text)}}, std::move(asJson),
	              {part.address});
}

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

} // namespace affresco::format
