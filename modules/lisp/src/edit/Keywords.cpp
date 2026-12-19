/// @file
/// The edit of one keyword of a node form (Edit.hpp): its value replaced where it is, a new one after the node's
/// head and id in the form's own layout, or the pair removed with the space before it.

#include <affresco/lisp/Edit.hpp>

#include "edit/SourceForms.hpp"

#include <affresco/core/Json.hpp>
#include <affresco/notation/Words.hpp>

#include <algorithm>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace affresco::lisp {

using edit::SourceForm;
using edit::SourceForms;
using notation::TokenKind;

namespace {

/// A keyword of a node form: its key's form and its value's.
struct Pair {
	std::size_t key = 0;   ///< The key's form.
	std::size_t value = 0; ///< The value's form.
};

/// Finds a keyword among a node form's `:key value` pairs.
/// @param forms The text's forms.
/// @param node The node's form.
/// @param key The keyword, without its ':'.
/// @return Its pair, or std::nullopt if the node hasn't it.
std::optional<Pair> pairOf(const SourceForms& forms, std::size_t node, std::string_view key) {
	const std::vector<std::size_t>& elements = forms.forms()[node].elements;
	for(std::size_t at = edit::propertiesStart(forms, node); at + 1 < elements.size(); ++at) {
		const SourceForm& element = forms.forms()[elements[at]];
		if(element.kind != TokenKind::Key || element.prefix != TokenKind::End) continue;
		const std::string_view written = forms.textOf(elements[at]);
		if(written.size() == key.size() + 1 && written.substr(1) == key) return Pair{elements[at], elements[at + 1]};
		++at; // its value
	}
	return std::nullopt;
}

/// The line break a text uses at a line's end.
/// @param text The text.
/// @param lineEnd Where the line's line feed is.
/// @return A carriage return and a line feed when the line ends with both, else a line feed.
std::string_view lineBreakAt(std::string_view text, std::size_t lineEnd) noexcept {
	return lineEnd > 0 && text[lineEnd - 1] == '\r' ? "\r\n" : "\n";
}

/// The text with a new `:key value` after a node's head and id: on the head's line when the next form is on it,
/// else on a line of its own after the head's, indented as the next form's line.
/// @param forms The text's forms.
/// @param text The text.
/// @param node The node's form.
/// @param pair The pair's text.
/// @return The new text.
std::string withPairAdded(const SourceForms& forms, std::string_view text, std::size_t node, std::string_view pair) {
	const SourceForm& form = forms.forms()[node];
	const std::size_t anchor = edit::propertiesStart(forms, node) - 1;
	const std::size_t anchorEnd = forms.forms()[form.elements[anchor]].end;
	const std::size_t nextStart =
	    anchor + 1 < form.elements.size() ? forms.forms()[form.elements[anchor + 1]].start : form.end - 1;
	std::string result(text);
	if(!text.substr(anchorEnd, nextStart - anchorEnd).contains('\n')) {
		result.insert(anchorEnd, " " + std::string(pair));
		return result;
	}
	const std::size_t lineEnd = text.find('\n', anchorEnd);
	const std::string_view lineBreak = lineBreakAt(text, lineEnd);
	const std::size_t nextLine = text.rfind('\n', nextStart - 1) + 1;
	std::size_t indentEnd = nextLine;
	while(indentEnd < nextStart && (text[indentEnd] == ' ' || text[indentEnd] == '\t')) ++indentEnd;
	std::string added(lineBreak);
	added.append(text.substr(nextLine, indentEnd - nextLine)).append(pair);
	result.insert(lineEnd + 1 - lineBreak.size(), added);
	return result;
}

/// The bytes a pair's removal takes when it starts its line: the whole line when it is alone on it; the pair and the
/// line's space before it when the node closes after it; else the pair and the space after it.
/// @param forms The text's forms.
/// @param text The text.
/// @param node The node's form.
/// @param pair The pair.
/// @param lineStart Where its line starts.
/// @return Where they start and end.
std::pair<std::size_t, std::size_t> removedLineBytes(const SourceForms& forms, std::string_view text, std::size_t node,
                                                     Pair pair, std::size_t lineStart) {
	const std::size_t valueEnd = forms.forms()[pair.value].end;
	const std::size_t after = edit::spacesAfter(text, valueEnd);
	if(after < text.size() && text[after] == '\n') return {lineStart, after + 1};
	if(after + 1 < text.size() && text[after] == '\r' && text[after + 1] == '\n') return {lineStart, after + 2};
	if(after + 1 == forms.forms()[node].end) {
		// The node closes after it: join the closing bracket to the line before, unless a comment ends that line
		const std::vector<std::size_t>& elements = forms.forms()[node].elements;
		const std::size_t before = *std::prev(std::ranges::find(elements, pair.key));
		const std::size_t beforeEnd = forms.forms()[before].end;
		if(edit::trailingCommentEnd(text, beforeEnd) == beforeEnd) return {beforeEnd, valueEnd};
	}
	return {forms.forms()[pair.key].start, after};
}

/// The bytes a pair's removal takes: the whole line when it is alone on it, else the pair and the space before it
/// (after it, when it starts its line).
/// @param forms The text's forms.
/// @param text The text.
/// @param node The node's form.
/// @param pair The pair.
/// @return Where they start and end.
std::pair<std::size_t, std::size_t> removedBytes(const SourceForms& forms, std::string_view text, std::size_t node,
                                                 Pair pair) {
	const std::size_t keyStart = forms.forms()[pair.key].start;
	const std::size_t valueEnd = forms.forms()[pair.value].end;
	const std::optional<std::size_t> lineStart = edit::lineStartBefore(text, keyStart);
	if(!lineStart) {
		std::size_t from = keyStart;
		while(from > 0 && (text[from - 1] == ' ' || text[from - 1] == '\t' || text[from - 1] == ',')) --from;
		return {from, valueEnd};
	}
	return removedLineBytes(forms, text, node, pair, *lineStart);
}

/// Runs a keyword edit on a literal node form, with the checks every edit makes.
/// @param text The text.
/// @param form Where the node's form starts.
/// @param key The keyword.
/// @param change What to do with the node's form and its pair, if it has one: gives the new text or a refusal.
/// @return The new text, or a refusal.
template <typename Change>
TextEdit keywordEdit(std::string_view text, TextPlace form, std::string_view key, const Change& change) {
	if(!notation::isPlainWord(key)) return {{}, "a keyword to edit is a plain word, not `" + std::string(key) + "`"};
	try {
		const SourceForms forms(text);
		std::size_t node = 0;
		if(const std::string refusal = edit::literalNodeAt(forms, text, form, node); !refusal.empty())
			return {{}, refusal};
		TextEdit result = change(forms, node, pairOf(forms, node, key));
		if(result.made()) static_cast<void>(SourceForms(result.text)); // the new text must still read
		return result;
	} catch(const DocumentError& error) {
		return {{}, edit::unreadable(error.what())};
	}
}

} // namespace

TextEdit setKeyword(std::string_view text, TextPlace form, std::string_view key, std::string_view value) {
	if(const std::string refusal = edit::notOneForm(value); !refusal.empty()) return {{}, refusal};
	return keywordEdit(text, form, key, [&](const SourceForms& forms, std::size_t node, std::optional<Pair> pair) {
		if(!pair)
			return TextEdit{withPairAdded(forms, text, node, ":" + std::string(key) + " " + std::string(value)), {}};
		const SourceForm& old = forms.forms()[pair->value];
		std::string result(text.substr(0, old.start));
		result.append(value).append(text.substr(old.end));
		return TextEdit{std::move(result), {}};
	});
}

TextEdit removeKeyword(std::string_view text, TextPlace form, std::string_view key) {
	return keywordEdit(text, form, key, [&](const SourceForms& forms, std::size_t node, std::optional<Pair> pair) {
		if(!pair) return TextEdit{{}, "the node has no keyword :" + std::string(key)};
		const auto [from, to] = removedBytes(forms, text, node, *pair);
		std::string result(text.substr(0, from));
		result.append(text.substr(to));
		return TextEdit{std::move(result), {}};
	});
}

} // namespace affresco::lisp
