#pragma once

/// @file
/// The program's half of Sculpt's edits (SculptEdits.hpp): the definition text that writes a part, edited as a person
/// would edit it (lisp/Edit.hpp), re-built and checked against the tree the same gesture gives a JSON document before
/// it is offered. Callers: SculptEdits.cpp and SculptStyle.cpp.

#include "SculptEdits.hpp"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace affresco::format {

/// A part a gesture acts on, found in the document as built.
struct Part {
	std::string address{};          ///< As the gesture named it.
	std::string pointer{};          ///< Its JSON Pointer in the document as built.
	const json* node = nullptr;     ///< Its node there.
	const json* siblings = nullptr; ///< Its parent's children there, itself among them; null for a key's part off them.
	std::size_t index = 0;          ///< Its place among them.
};

/// A keyword's new value on one part's form (programKeyword()).
struct KeywordValue {
	const Part* part = nullptr; ///< The part, found by findForm().
	std::string value{};        ///< The value's text (lisp::keywordValueText()), or "" to remove the keyword.
	std::string key{};          ///< The keyword, without ':'; empty for the one programKeyword() is given.
};

/// What a program writes as one keyword's value on a part's form (keywordText()).
struct WrittenValue {
	std::optional<std::string> text{}; ///< The value's text; std::nullopt when the form has no such keyword.
	std::optional<std::string> why{};  ///< When the program doesn't write the part as a form of its own: why.
};

/// Finds a part a gesture sets a key of its own on (a node, a repeat's included), where an edit can reach it.
/// Defined in SculptEdits.cpp, with the finding Sculpt's own gestures do.
/// @param documents The document.
/// @param address "#id" or a JSON Pointer to a node.
/// @param gesture The gesture in a sentence, for a request ("Make this part translucent").
/// @return The part, with no siblings when it is off a parent's children; or the refusal or request that ends the
/// gesture.
[[nodiscard]] std::variant<Part, SculptPlan> keyPart(const SculptDocuments& documents, std::string_view address,
                                                     const std::string& gesture);

/// Whether a program writes a part as a form of its own, among literal siblings.
/// @param source The document as versioned, with its `program` section.
/// @param part The part.
/// @return std::nullopt if it does; else what makes it otherwise, a phrase for the assistant's request ("made by a
/// view's call").
[[nodiscard]] std::optional<std::string> findForm(const json& source, const Part& part);

/// Plans a move in a program: the part's form takes its sibling's slot in the parent form, or, among siblings a call
/// or a map makes, is cut and written again at its place among them.
/// @param documents The document.
/// @param part The part, found by findForm().
/// @param toIndex Its place among its siblings, counted without it.
/// @param asJson The plan the gesture is in a JSON document: its patch gives the tree expected, its text the message.
/// @return The plan: the definition's text replaced, or a request when the text can't take it.
[[nodiscard]] SculptPlan programMove(const SculptDocuments& documents, const Part& part, std::size_t toIndex,
                                     SculptPlan asJson);

/// Plans a move in a program into another node: the part's form cut from its parent's text, its line with it when it
/// is alone on one, and written among the node's child forms, laid out as they are; in one definition or across two.
/// @param documents The document.
/// @param part The part, found by findForm().
/// @param into The node it goes into, its children as built in Part::siblings (null for none).
/// @param toIndex Its place among the node's children.
/// @param asJson The plan the gesture is in a JSON document: its patch gives the tree expected, its text the message.
/// @return The plan: the definitions' texts replaced, or a request when the text can't take it.
[[nodiscard]] SculptPlan programMoveInto(const SculptDocuments& documents, const Part& part, const Part& into,
                                         std::size_t toIndex, SculptPlan asJson);
/// Plans removing parts in a program: each one's form deleted from its parent's text, with its line when it is alone
/// on one.
/// @param documents The document.
/// @param parts The parts, found by findForm(), none inside another.
/// @param asJson The plan the gesture is in a JSON document: its patch gives the tree expected, its text the message.
/// @return The plan, or a request when the text can't take it.
[[nodiscard]] SculptPlan programRemove(const SculptDocuments& documents, const std::vector<const Part*>& parts,
                                       SculptPlan asJson);
/// Plans tucking parts in a program, or bringing them back: `:tucked true` set on each part's form, or removed.
/// @param documents The document.
/// @param parts The parts that change, found by findForm().
/// @param tucked Whether to tuck them.
/// @param asJson The plan the gesture is in a JSON document: its patch gives the tree expected, its text the message.
/// @return The plan, or a request when the text can't take it.
[[nodiscard]] SculptPlan programTuck(const SculptDocuments& documents, const std::vector<const Part*>& parts,
                                     bool tucked, SculptPlan asJson);

/// Plans setting keywords on parts' forms, or removing them: Style's `:backdrop` and `:elevation`, as tucking sets
/// `:tucked`.
/// @param documents The document.
/// @param values Each new value: a part may have several, each of its own keyword.
/// @param key The keyword, without ':', of the values that name none.
/// @param asJson The plan the gesture is in a JSON document: its patch gives the tree expected, its text the message.
/// @return The plan, or a request when the text can't take it.
[[nodiscard]] SculptPlan programKeyword(const SculptDocuments& documents, const std::vector<KeywordValue>& values,
                                        const std::string& key, SculptPlan asJson);

/// The text a program writes as one keyword's value on a part's form.
/// @param source The document as versioned, with its `program` section.
/// @param part The part.
/// @param key The keyword, without ':'.
/// @return The value's text, none when the form has no such keyword, or why the part isn't a form of its own.
[[nodiscard]] WrittenValue keywordText(const json& source, const Part& part, std::string_view key);

/// Where the form that starts at an offset of a text of Lisp ends, read by characters with nothing run: a list, a
/// vector or a map to its closing bracket, a string to its closing quote, else a word; with its prefixes (`~`, `~@`,
/// `'`, `` ` ``, `#`).
/// @param text The text.
/// @param at Where the form starts, past any space.
/// @return The offset past its end, or std::nullopt if it doesn't end in the text.
[[nodiscard]] std::optional<std::size_t> formEnd(std::string_view text, std::size_t at);

/// A plan that asks the assistant, as the program can't take a gesture as written.
/// @param asJson The gesture's JSON plan, for its message.
/// @param parts The addresses it is about.
/// @param why Why the program can't take it.
/// @return The plan: the plan's text as a request, with why.
[[nodiscard]] SculptPlan askInstead(const SculptPlan& asJson, std::vector<std::string> parts, const std::string& why);

/// The plan for definitions' new texts, if the program they make builds the tree the gesture's JSON plan expects.
/// @param documents The document.
/// @param texts The new texts, by file and definition.
/// @param asJson The gesture's JSON plan.
/// @param parts The addresses the gesture is about, for a request.
/// @return The plan, its patch replacing the texts; or a request.
[[nodiscard]] SculptPlan landed(const SculptDocuments& documents,
                                const std::map<std::pair<std::string, std::string>, std::string>& texts,
                                SculptPlan asJson, std::vector<std::string> parts);

} // namespace affresco::format
