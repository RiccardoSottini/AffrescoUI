/// @file
/// TextEditor's edits as a script makes them: insert text, remove a range, find where a step lands; and what it tells
/// assistive technologies.

#include "affresco/render/Accessibility.hpp"
#include "affresco/render/TextEditor.hpp"
#include "affresco/render/TextModel.hpp"

#include "affresco/core/Utf8.hpp"
#include "window/AccessibleText.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace affresco {

bool TextEditor::insertText(std::string_view utf8) {
	const std::u32string text = detail::fromUtf8(utf8);
	if(!editable() || (text.empty() && !hasSelection())) return false;
	beginEdit(Edit::Other);
	replaceSelection(text);
	endEdit();
	return true;
}

std::string TextEditor::removeText(Position from, Position to) {
	from = clamped(from);
	to = clamped(to);
	if(to < from) std::swap(from, to);
	if(!editable() || from == to) return "";
	std::string removed = detail::toUtf8(textIn(from, to));
	beginEdit(Edit::Other);
	setSelection(from, to);
	replaceSelection({});
	endEdit();
	return removed;
}

std::string TextEditor::textBetween(Position from, Position to) const {
	from = clamped(from);
	to = clamped(to);
	if(to < from) std::swap(from, to);
	return detail::toUtf8(textIn(from, to));
}

// Only the start is read, not a copy of the whole file: a byte past the cap is all cappedText() looks at to cut. The
// caret is told while it is within it
void TextEditor::describeElement(AccessibleNode& node) const {
	const TextModel& text = model();
	node.entry = textEntry();
	node.value = detail::cappedText(text.textIn({}, text.positionOf(std::min(text.size(), maxAccessibleText + 1))));
	const std::size_t from = text.offsetOf(anchor()), to = text.offsetOf(caret());
	if(std::max(from, to) > node.value.size()) return;
	const std::string_view value = node.value;
	node.selection = std::pair{detail::codePoints(value.substr(0, from)), detail::codePoints(value.substr(0, to))};
}

TextEditor::Position TextEditor::nextPosition(Position from, bool forward, bool word) const {
	return step(clamped(from), forward, word);
}

} // namespace affresco
