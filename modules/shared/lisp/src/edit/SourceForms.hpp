/// @file
/// The forms of a text as the source edits (Edit.hpp) see them: where each starts and ends, which form holds it,
/// whether it is read as data (a node) or run, and which form makes it; with the places of a text by line and column.

#pragma once

#include <affresco/lisp/Edit.hpp>
#include <affresco/notation/Lexer.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::lisp::edit {

/// No form: the parent of a top-level form.
inline constexpr std::size_t noForm = static_cast<std::size_t>(-1);

/// One form of a text.
struct SourceForm {
	std::size_t start = 0;                                 ///< Where its text starts: its first prefix, else its token.
	std::size_t open = 0;                                  ///< Where its first token past the prefixes starts.
	std::size_t end = 0;                                   ///< Just past its last byte.
	notation::TokenKind kind = notation::TokenKind::End;   ///< That token's kind: a bracket, a word, a key...
	notation::TokenKind prefix = notation::TokenKind::End; ///< Its first prefix (`~`, a backquote...); End if none.
	bool data = false;                                     ///< Whether it is read as data (a node), not run.
	std::size_t parent = noForm;                           ///< The form that holds it.
	std::vector<std::size_t> elements;                     ///< A bracket's forms, in order, by index.
};

/// A text's forms, in the order they start: a form comes before those it holds.
class SourceForms {
public:
	/// Reads a text's forms.
	/// @param text The text; it must outlive this.
	/// @throws DocumentError If it can't be read, or nests deeper than the notation allows.
	explicit SourceForms(std::string_view text);

	/// The forms.
	/// @return Them, the top-level ones those with no parent.
	[[nodiscard]] const std::vector<SourceForm>& forms() const noexcept { return forms_; }

	/// The text of a form, prefixes included.
	/// @param index The form.
	/// @return Its text.
	[[nodiscard]] std::string_view textOf(std::size_t index) const;

	/// The head of a list form: its first element's text when that is a word.
	/// @param index The form.
	/// @return The head, or "" when it has none.
	[[nodiscard]] std::string_view headOf(std::size_t index) const;

	/// The list form whose '(' is at an offset.
	/// @param offset The offset, in bytes.
	/// @return The form, or std::nullopt if no list opens there.
	[[nodiscard]] std::optional<std::size_t> listAt(std::size_t offset) const;

	/// Tells whether a form is a node written out here, built once wherever its definition is: a list read as data,
	/// with a word for its head, whose forms around it up to its definition are data or forms that run their
	/// branches at most once (`if`, `when`, `let`...), never a `repeat`, a `map` or a call.
	/// @param index The form.
	/// @return Why it isn't, in one line; "" when it is.
	[[nodiscard]] std::string notLiteralNode(std::size_t index) const;

	/// The top-level form that holds a form.
	/// @param index The form.
	/// @return Its top-level form, itself when it is one.
	[[nodiscard]] std::size_t topOf(std::size_t index) const;

private:
	/// Reads one form and the forms it holds.
	/// @param lexer The lexer.
	/// @param token The form's first token, already read.
	/// @param parent The form that holds it.
	/// @param data Whether its context reads it as data.
	/// @param depth How deep it is.
	/// @return Its index.
	std::size_t read(notation::Lexer& lexer, notation::Token token, std::size_t parent, bool data, std::size_t depth);

	/// Reads the forms a bracket holds, up to its closing bracket.
	/// @param lexer The lexer, past the opening bracket.
	/// @param index The bracket's form.
	/// @param depth How deep it is.
	void readElements(notation::Lexer& lexer, std::size_t index, std::size_t depth);

	std::string_view text_;         ///< See the constructor.
	std::vector<SourceForm> forms_; ///< See forms().
};

/// Where a node form's properties start among its elements: past its head and the `#id` right after it.
/// @param forms The text's forms.
/// @param node The node's form.
/// @return The index of its first element after them.
[[nodiscard]] std::size_t propertiesStart(const SourceForms& forms, std::size_t node);

/// The byte offset of a place in a text.
/// @param text The text.
/// @param place The place.
/// @return The offset, or std::nullopt if the text has no such place.
[[nodiscard]] std::optional<std::size_t> offsetOf(std::string_view text, TextPlace place) noexcept;

/// The place of an offset in a text, for refusals.
/// @param text The text.
/// @param offset The offset.
/// @return The place.
[[nodiscard]] TextPlace placeOf(std::string_view text, std::size_t offset) noexcept;

/// Where a form's line starts, and whether only spaces stand between there and the form.
/// @param text The text.
/// @param offset Where the form starts.
/// @return The line's start, or std::nullopt when something but spaces comes first on the line.
[[nodiscard]] std::optional<std::size_t> lineStartBefore(std::string_view text, std::size_t offset) noexcept;

/// Where the spaces after an offset end, on its line (spaces, tabs and commas).
/// @param text The text.
/// @param offset The offset.
/// @return Their end.
[[nodiscard]] std::size_t spacesAfter(std::string_view text, std::size_t offset) noexcept;

/// Where the comment that ends a form's line ends, when only spaces stand between them.
/// @param text The text.
/// @param end Where the form ends.
/// @return The comment's end (before the line break), or `end` when there is none.
[[nodiscard]] std::size_t trailingCommentEnd(std::string_view text, std::size_t end) noexcept;

/// The node form at a place, checked to be written out literally (SourceForms::notLiteralNode()).
/// @param forms The text's forms.
/// @param text The text.
/// @param place Where the form's '(' is.
/// @param index Set to the form.
/// @return Why it can't be edited, in one line; "" when it can.
[[nodiscard]] std::string literalNodeAt(const SourceForms& forms, std::string_view text, TextPlace place,
                                        std::size_t& index);

/// Refuses a value's text that isn't exactly one form.
/// @param value The text.
/// @return Why, in one line; "" when it is one form.
[[nodiscard]] std::string notOneForm(std::string_view value);

/// The text of an exception's message, as a refusal that the text can't be read.
/// @param message The message.
/// @return The refusal.
[[nodiscard]] std::string unreadable(std::string_view message);

} // namespace affresco::lisp::edit
