/// @file
/// Edits written into a program's source text, the way a person would make them by hand: move one child among its
/// siblings, set or remove one keyword of a node, add a state key. Each keeps every other byte, the comments and the
/// layout included, and refuses with a one-line reason a part that the text doesn't write out literally (made in a
/// `repeat`, a `map`, a view's call or a splice), so that the caller can ask instead. The caller re-builds the new text
/// and checks its tree is the one expected before it lands: the edit only places text.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::lisp {

/// A place in a text, as the source map gives it (NodePlace): a line from 1 and a column from 1, in characters.
struct TextPlace {
	std::size_t line = 1;   ///< The line, from 1.
	std::size_t column = 1; ///< The column, from 1, in characters.
};

/// A place in a file as a place in a part of it, such as one definition's text (Entry::text), which starts at
/// another place of the file (Entry::line, Entry::column).
/// @param place The place in the file.
/// @param start Where the part starts in the file.
/// @return The place counted from the part's start, which is line 1, column 1. A place before the start gives line 0.
[[nodiscard]] TextPlace placeWithin(TextPlace place, TextPlace start) noexcept;

/// What an edit of a text gives: the new text, or why it can't be made.
struct TextEdit {
	std::string text;    ///< The new text, when it was made.
	std::string refusal; ///< Why it wasn't, in one line; empty when it was.

	/// Whether the edit was made.
	/// @return true if it was.
	[[nodiscard]] bool made() const noexcept { return refusal.empty(); }
};

/// One child form of a node form, as its text writes it.
struct ChildForm {
	TextPlace place;     ///< Where it starts: its '(', or its string's '"', or the prefix before it (`~`, `~@`).
	std::string head;    ///< Its head, for a node or a call (`button#save`, `repeat`); "" for a string.
	bool literal = true; ///< Whether it is written out here: a node or a text, not one worked out (`~(...)`, `~@`).
};

/// The child forms of the node form that starts at a place: the forms after its keywords, in order, each a child of the
/// node in its built tree, but that a form worked out (`~(...)`) may make no child or a list of them (`~@`). The
/// caller maps the built children to these by their places (NodePlace).
/// @param text The text.
/// @param parent Where the node's form starts in the text: its '('.
/// @param children Set to its children.
/// @return Why there are none to give, in one line; "" when they were given.
[[nodiscard]] std::string childFormsOf(std::string_view text, TextPlace parent, std::vector<ChildForm>& children);

/// Moves one child form of a node form among its siblings: its text, with the comment lines just above it and the
/// one that ends its line, takes the slot of the sibling at `to`, and the others shift; the space between the
/// slots stays where it was, so the layout is kept. Moving it back (`to`, `from`) gives the same bytes.
/// @param text The text.
/// @param parent Where the node's form starts in the text: its '('.
/// @param from The child to move, by its index in childFormsOf().
/// @param to The index it ends at.
/// @return The new text, or a refusal: the node isn't written out literally, the child isn't, an index is out of
/// range, or a comment would end up before a form on its line.
[[nodiscard]] TextEdit reorderChild(std::string_view text, TextPlace parent, std::size_t from, std::size_t to);

/// Sets one keyword of a node form: replaces its value where it is, else adds `:key value` after the node's head and
/// id, on the head's line when the next form is on it, else on a line of its own with the next form's indentation.
/// removeKeyword() of a keyword this added gives the same bytes back.
/// @param text The text.
/// @param form Where the node's form starts in the text: its '('.
/// @param key The keyword, without its ':': a plain word (`tucked`).
/// @param value The value's text, exactly one form (`true`, `~state.query`).
/// @return The new text, or a refusal: the node isn't written out literally, the key isn't a plain word, or the
/// value isn't one form.
[[nodiscard]] TextEdit setKeyword(std::string_view text, TextPlace form, std::string_view key, std::string_view value);

/// Removes one keyword and its value from a node form, with the space before them; a line it alone was on goes.
/// @param text The text.
/// @param form Where the node's form starts in the text: its '('.
/// @param key The keyword, without its ':'.
/// @return The new text, or a refusal: the node isn't written out literally, or it has no such keyword.
[[nodiscard]] TextEdit removeKeyword(std::string_view text, TextPlace form, std::string_view key);

/// Adds `(defstate name value)` to a program file's text: after its last defstate, separated from it as that one is
/// from the form before; else after its `ns` form, else at its end, after a blank line.
/// @param text The file's text.
/// @param name The state key: a plain word that no top-level form of the text defines.
/// @param value The value's text, exactly one form (`""`, `[]`).
/// @return The new text, or a refusal: the name isn't a plain word or is defined, or the value isn't one form.
[[nodiscard]] TextEdit addDefstate(std::string_view text, std::string_view name, std::string_view value);

/// Removes a top-level `(defstate name ...)` form from a program file's text, with the space before it:
/// addDefstate()'s inverse.
/// @param text The file's text.
/// @param name The state key.
/// @return The new text, or a refusal: no defstate of that name.
[[nodiscard]] TextEdit removeDefstate(std::string_view text, std::string_view name);

} // namespace affresco::lisp
