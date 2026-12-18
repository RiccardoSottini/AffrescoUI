/// @file
/// A node form's children as its text writes them, and the move of one among its siblings (Edit.hpp): each child's
/// text, with its comments, is a unit; the units change slots and the space between the slots stays.

#include <affresco/lisp/Edit.hpp>

#include "edit/SourceForms.hpp"

#include <affresco/core/Json.hpp>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace affresco::lisp {

using edit::SourceForm;
using edit::SourceForms;
using notation::TokenKind;

namespace {

/// One child's text as it moves: the form, the comment lines just above it and the comment that ends its line.
struct Unit {
	std::size_t start = 0;        ///< Where it starts: its first comment line's ';', else the form.
	std::size_t end = 0;          ///< Where it ends: its line's comment's end, else the form's.
	bool leadingComment = false;  ///< Whether it starts with a comment line, which needs a line of its own.
	bool trailingComment = false; ///< Whether it ends with a comment, which needs the line's end.
	bool firstOnLine = false; ///< Whether only spaces stand before it on its line: its slot takes a leading comment.
	bool lastOnLine = false;  ///< Whether only spaces follow it on its line: its slot takes a trailing comment.
};

/// The indices of a node form's children among the text's forms: the elements past its head, its id and its
/// `:key value` pairs.
/// @param forms The text's forms.
/// @param node The node's form.
/// @return The children, in order.
std::vector<std::size_t> childrenOf(const SourceForms& forms, std::size_t node) {
	const std::vector<std::size_t>& elements = forms.forms()[node].elements;
	std::vector<std::size_t> children;
	for(std::size_t at = edit::propertiesStart(forms, node); at < elements.size(); ++at) {
		const SourceForm& element = forms.forms()[elements[at]];
		if(element.kind == TokenKind::Key && element.prefix == TokenKind::End) ++at; // its value
		else children.push_back(elements[at]);
	}
	return children;
}

/// Tells whether a child form is written out here: a node or a text, with no prefix.
/// @param forms The text's forms.
/// @param child The child's form.
/// @return true if it is.
bool isLiteralChild(const SourceForms& forms, std::size_t child) {
	const SourceForm& form = forms.forms()[child];
	if(form.prefix != TokenKind::End) return false;
	return form.kind == TokenKind::String || (form.kind == TokenKind::OpenNode && !forms.headOf(child).empty());
}

/// The start of a child's unit: the comment lines just above it, up to a blank line or the line of what comes before.
/// @param text The text.
/// @param start Where the child's form starts.
/// @param gapStart Where the space before it starts: past what comes before and the comment ending its line.
/// @return The unit's start.
std::size_t unitStart(std::string_view text, std::size_t start, std::size_t gapStart) {
	for(;;) {
		const std::optional<std::size_t> lineStart = edit::lineStartBefore(text, start);
		if(!lineStart || *lineStart == 0) return start;
		const std::size_t aboveEnd = *lineStart - 1; // the line break that ends the line above
		const std::size_t previousBreak = aboveEnd == 0 ? std::string_view::npos : text.rfind('\n', aboveEnd - 1);
		const std::size_t aboveStart = previousBreak == std::string_view::npos ? 0 : previousBreak + 1;
		if(aboveStart < gapStart) return start;
		const std::size_t comment = edit::spacesAfter(text, aboveStart);
		if(comment >= aboveEnd || text[comment] != ';') return start;
		start = comment;
	}
}

/// The units of a node form's children.
/// @param forms The text's forms.
/// @param text The text.
/// @param node The node's form.
/// @param children Its children (childrenOf()).
/// @return Their units, in order.
std::vector<Unit> unitsOf(const SourceForms& forms, std::string_view text, std::size_t node,
                          const std::vector<std::size_t>& children) {
	const std::vector<std::size_t>& elements = forms.forms()[node].elements;
	std::vector<Unit> units;
	units.reserve(children.size());
	for(const std::size_t child : children) {
		const SourceForm& form = forms.forms()[child];
		const auto position = std::ranges::find(elements, child);
		const SourceForm& before = forms.forms()[*std::prev(position)];
		Unit unit;
		unit.start = unitStart(text, form.start, edit::trailingCommentEnd(text, before.end));
		unit.end = edit::trailingCommentEnd(text, form.end);
		unit.leadingComment = unit.start != form.start;
		unit.trailingComment = unit.end != form.end;
		unit.firstOnLine = edit::lineStartBefore(text, unit.start).has_value();
		const std::size_t after = edit::spacesAfter(text, unit.end);
		unit.lastOnLine = after >= text.size() || text[after] == '\n' || text[after] == '\r';
		units.push_back(unit);
	}
	return units;
}

/// The text with the units in a new order, each in the slot of the unit that was there.
/// @param text The text.
/// @param units The units, in the text's order.
/// @param order The units' new order, by index.
/// @return The new text, or a refusal when a unit's comment doesn't fit its new slot.
TextEdit arranged(std::string_view text, const std::vector<Unit>& units, const std::vector<std::size_t>& order) {
	TextEdit result;
	result.text.reserve(text.size());
	result.text.append(text.substr(0, units.front().start));
	for(std::size_t slot = 0; slot < order.size(); ++slot) {
		const Unit& unit = units[order[slot]];
		if(unit.leadingComment && !units[slot].firstOnLine)
			return {{}, "the comment above the child would end up after a form on its line"};
		if(unit.trailingComment && !units[slot].lastOnLine)
			return {{}, "the comment after the child would end up before a form on its line"};
		result.text.append(text.substr(unit.start, unit.end - unit.start));
		const std::size_t gapEnd = slot + 1 < units.size() ? units[slot + 1].start : text.size();
		result.text.append(text.substr(units[slot].end, gapEnd - units[slot].end));
	}
	return result;
}

/// The node form at a place and its children, checked.
/// @param forms The text's forms.
/// @param text The text.
/// @param parent Where the node's form starts.
/// @param node Set to the node's form.
/// @param children Set to its children.
/// @return Why it can't be used, in one line; "" when it can.
std::string nodeAndChildren(const SourceForms& forms, std::string_view text, TextPlace parent, std::size_t& node,
                            std::vector<std::size_t>& children) {
	if(const std::string refusal = edit::literalNodeAt(forms, text, parent, node); !refusal.empty()) return refusal;
	children = childrenOf(forms, node);
	return {};
}

} // namespace

TextPlace placeWithin(TextPlace place, TextPlace start) noexcept {
	if(place.line < start.line || (place.line == start.line && place.column < start.column)) return {0, 0};
	if(place.line == start.line) return {1, place.column - start.column + 1};
	return {place.line - start.line + 1, place.column};
}

std::string childFormsOf(std::string_view text, TextPlace parent, std::vector<ChildForm>& children) {
	children.clear();
	try {
		const SourceForms forms(text);
		std::size_t node = 0;
		std::vector<std::size_t> indices;
		if(const std::string refusal = nodeAndChildren(forms, text, parent, node, indices); !refusal.empty())
			return refusal;
		for(const std::size_t child : indices)
			children.push_back(ChildForm{edit::placeOf(text, forms.forms()[child].start),
			                             std::string(forms.headOf(child)), isLiteralChild(forms, child)});
	} catch(const DocumentError& error) {
		return edit::unreadable(error.what());
	}
	return {};
}

TextEdit reorderChild(std::string_view text, TextPlace parent, std::size_t from, std::size_t to) {
	try {
		const SourceForms forms(text);
		std::size_t node = 0;
		std::vector<std::size_t> children;
		if(const std::string refusal = nodeAndChildren(forms, text, parent, node, children); !refusal.empty())
			return {{}, refusal};
		if(from >= children.size() || to >= children.size())
			return {{},
			        "the node has " + std::to_string(children.size()) + " children, so no child " +
			            std::to_string(std::max(from, to))};
		if(!isLiteralChild(forms, children[from])) {
			const std::string_view head = forms.headOf(children[from]);
			return {{},
			        "the child is worked out" +
			            (head.empty() ? std::string() : " by `" + notation::Lexer::excerpt(head) + "`") +
			            ", not written here: ask the assistant"};
		}
		if(from == to) return {std::string(text), {}};
		std::vector<std::size_t> order(children.size());
		for(std::size_t index = 0; index < order.size(); ++index) order[index] = index;
		order.erase(order.begin() + static_cast<std::ptrdiff_t>(from));
		order.insert(order.begin() + static_cast<std::ptrdiff_t>(to), from);
		TextEdit result = arranged(text, unitsOf(forms, text, node, children), order);
		if(result.made()) static_cast<void>(SourceForms(result.text)); // the new text must still read
		return result;
	} catch(const DocumentError& error) {
		return {{}, edit::unreadable(error.what())};
	}
}

} // namespace affresco::lisp
