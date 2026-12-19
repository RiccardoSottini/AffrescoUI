#pragma once

/// @file
/// The program's half of Sculpt and Wire's edits (SculptEdits.hpp): the definition text that writes a part, edited
/// as a person would edit it (lisp/Edit.hpp), re-built and checked against the tree the same gesture gives a JSON
/// document before it is offered. Callers: SculptEdits.cpp only.

#include "SculptEdits.hpp"

#include <optional>
#include <string>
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

/// What a filter wire writes (planFilterWire()).
struct WireChange {
	const Part* text = nullptr; ///< The text's part.
	const Part* list = nullptr; ///< The collection's part.
	std::string state{};        ///< The state value it adds for the text to write, or "" when the text writes one.
	std::string binding{};      ///< What the text writes, as its `bind` says ("state.search").
	std::string filter{};       ///< The collection's `filter` ("{{state.search}}").
};

/// Whether a program writes a part as a form of its own, among literal siblings.
/// @param source The document as versioned, with its `program` section.
/// @param part The part.
/// @return std::nullopt if it does; else what makes it otherwise, a phrase for the assistant's request ("made by a
/// view's call").
[[nodiscard]] std::optional<std::string> findForm(const json& source, const Part& part);

/// Plans a move in a program: the part's form takes its sibling's slot in the parent form.
/// @param documents The document.
/// @param part The part, found by findForm().
/// @param toIndex Its place among its siblings, counted without it.
/// @param asJson The plan the gesture is in a JSON document: its patch gives the tree expected, its text the message.
/// @return The plan: the definition's text replaced, or a request when the text can't take it.
[[nodiscard]] SculptPlan programMove(const SculptDocuments& documents, const Part& part, std::size_t toIndex,
                                     SculptPlan asJson);

/// Plans tucking parts in a program, or bringing them back: `:tucked true` set on each part's form, or removed.
/// @param documents The document.
/// @param parts The parts that change, found by findForm().
/// @param tucked Whether to tuck them.
/// @param asJson The plan the gesture is in a JSON document: its patch gives the tree expected, its text the message.
/// @return The plan, or a request when the text can't take it.
[[nodiscard]] SculptPlan programTuck(const SculptDocuments& documents, const std::vector<const Part*>& parts,
                                     bool tucked, SculptPlan asJson);

/// Plans a filter wire in a program: a `defstate` for the text when it writes none, its `:bind`, and the
/// collection's `:filter`.
/// @param documents The document.
/// @param change What the wire writes.
/// @param asJson The plan the gesture is in a JSON document: its patch gives the tree expected, its text the message.
/// @return The plan, or a request when the text can't take it.
[[nodiscard]] SculptPlan programWire(const SculptDocuments& documents, const WireChange& change, SculptPlan asJson);

} // namespace affresco::format
