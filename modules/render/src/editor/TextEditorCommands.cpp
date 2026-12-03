/// @file
/// @brief TextEditor's named commands, for key bindings and screens: selections, line operations, case conversion,
/// transpose and comment toggling.

#include "affresco/render/TextEditor.hpp"

#include "detail/Utf8.hpp"
#include "editor/TextEditorShared.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace affresco {

using editor::isBlank;
using editor::wordAround;

namespace {

/// @brief A letter's capital, for ASCII and Latin-1 (others are kept).
/// @param c The code point.
/// @return Its capital, or @p c.
char32_t upper(char32_t c) noexcept {
	if((c >= U'a' && c <= U'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7)) return c - 0x20;
	return c;
}

/// @brief A letter's small form, for ASCII and Latin-1 (others are kept).
/// @param c The code point.
/// @return Its small form, or @p c.
char32_t lower(char32_t c) noexcept {
	if((c >= U'A' && c <= U'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7)) return c + 0x20;
	return c;
}

/// @brief Converts the case of a text.
/// @param text The text.
/// @param how "upperCase", "lowerCase", "titleCase" (each word's first letter capital) or "swapCase".
/// @return The text converted.
std::u32string convertCase(std::u32string text, std::string_view how) {
	bool wordStart = true;
	for(char32_t& c : text) {
		const bool letter = upper(c) != lower(c);
		if(how == "upperCase") c = upper(c);
		else if(how == "lowerCase") c = lower(c);
		else if(how == "swapCase") c = c == upper(c) ? lower(c) : upper(c);
		else c = wordStart ? upper(c) : lower(c);
		wordStart = !letter && !editor::isWord(c);
	}
	return text;
}

/// @brief Moves a position on a line by an insertion (or a removal) at a column.
/// @param at The position.
/// @param line The line edited.
/// @param column Where.
/// @param change Code points inserted (negative: removed).
void shiftColumn(TextPosition& at, std::size_t line, std::size_t column, long change) noexcept {
	if(at.line != line || at.column < column) return;
	at.column = static_cast<std::size_t>(std::max(static_cast<long>(column), static_cast<long>(at.column) + change));
}

/// @brief A position moved by whole lines.
/// @param at The position.
/// @param by Lines down (negative: up).
TextPosition movedBy(TextPosition at, long by) noexcept {
	return {static_cast<std::size_t>(static_cast<long>(at.line) + by), at.column};
}

} // namespace

const std::vector<std::string_view>& TextEditor::commandNames() {
	static const std::vector<std::string_view> names = {"expandToLine",   "expandToWord",     "selectAllOccurrences",
	                                                    "splitIntoLines", "insertLineBefore", "insertLineAfter",
	                                                    "duplicateLines", "deleteLines",      "moveLinesUp",
	                                                    "moveLinesDown",  "joinLines",        "sortLines",
	                                                    "reverseLines",   "uniqueLines",      "upperCase",
	                                                    "lowerCase",      "titleCase",        "swapCase",
	                                                    "transpose",      "toggleComment",    "undo",
	                                                    "redo",           "cut",              "copy",
	                                                    "paste",          "selectAll",        "indentLines",
	                                                    "outdentLines",   "unfoldAll",        "recenter",
	                                                    "recenterTop",    "recenterBottom"};
	return names;
}

bool TextEditor::runCommand(std::string_view name) {
	/// @brief One of the editor's own commands: its name and what it runs.
	struct Command {
		std::string_view label{};           ///< Its name.
		void (*run)(TextEditor&) = nullptr; ///< Runs it.
	};
	static constexpr std::array<Command, 7> commands{{
	    {"expandToLine", [](TextEditor& editor) { editor.expandToLine(); }},
	    {"expandToWord", [](TextEditor& editor) { editor.expandToWord(); }},
	    {"selectAllOccurrences", [](TextEditor& editor) { editor.selectAllOccurrences(); }},
	    {"splitIntoLines", [](TextEditor& editor) { editor.splitIntoLines(); }},
	    {"insertLineBefore", [](TextEditor& editor) { editor.insertLine(false); }},
	    {"insertLineAfter", [](TextEditor& editor) { editor.insertLine(true); }},
	    {"toggleComment", [](TextEditor& editor) { editor.toggleComment("//"); }},
	}};
	for(const Command& command : commands) {
		if(command.label != name) continue;
		command.run(*this);
		return true;
	}
	return viewCommand(name) || lineCommand(name) || textCommand(name) || editCommand(name);
}

void TextEditor::expandToLine() {
	const auto [from, to] = selection();
	std::size_t end = selectedLines().second + 1;
	if(hasSelection() && from.column == 0 && to.column == 0) end = to.line + 1; // whole lines: one more
	clearCursors();
	anchor_ = {from.line, 0};
	moveCaret(end < lines_.size() ? Position{end, 0} : Position{lines_.size() - 1, lines_.back().size()}, true);
}

void TextEditor::expandToWord() {
	if(!hasSelection()) selectWord(caret_);
}

void TextEditor::selectAllOccurrences() {
	if(!hasSelection()) selectWord(caret_);
	for(std::size_t before = SIZE_MAX; before != cursors_.size();) {
		before = cursors_.size();
		selectNextOccurrence();
	}
	onCaretMoved(caret_);
}

void TextEditor::splitIntoLines() {
	const auto [from, to] = selection();
	if(from.line == to.line) return;
	clearCursors();
	setSelection(from, {from.line, lines_[from.line].size()});
	for(std::size_t line = from.line + 1; line <= to.line; ++line)
		if(line < to.line || to.column > 0)
			addCursor({{line, 0}, {line, line == to.line ? to.column : lines_[line].size()}});
	revealCaret();
	onCaretMoved(caret_);
}

void TextEditor::insertLine(bool after) {
	if(!editable()) return;
	clearCursors();
	const std::size_t line = caret_.line, indent = indentOf(line);
	beginEdit(Edit::Other);
	if(after) {
		insert({line, lines_[line].size()}, U"\n" + std::u32string(indent, U' '));
		caret_ = anchor_ = {line + 1, indent};
	} else {
		insert({line, 0}, std::u32string(indent, U' ') + U"\n");
		caret_ = anchor_ = {line, indent};
	}
	endEdit();
}

bool TextEditor::viewCommand(std::string_view name) {
	if(name != "recenter" && name != "recenterTop" && name != "recenterBottom") return false;
	// The caret's row to the middle, the top or the bottom of the view, as far as the text lets it scroll
	const float lh = lineHeight(), height = frame().height() - textPadding;
	const float top = static_cast<float>(rowOf(caret_)) * lh;
	const float y = name == "recenterTop"      ? top
	                : name == "recenterBottom" ? top + lh - height
	                                           : top - std::floor((height - lh) / 2.0f / lh) * lh;
	setScroll({scroll_.x, std::max(y, 0.0f)});
	return true;
}

void TextEditor::selectRange(Position anchor, Position caret) {
	clearCursors();
	anchor_ = clamped(anchor);
	moveCaret(clamped(caret), true);
	onCaretMoved(caret_); // even if it was there: a screen asking for it may need the answer
}

std::pair<bool, std::size_t> TextEditor::commentedAt(std::size_t first, std::size_t last,
                                                     std::u32string_view mark) const {
	bool commented = true;
	std::size_t indent = SIZE_MAX;
	for(std::size_t line = first; line <= last; ++line) {
		const std::u32string& text = lines_[line]; // indentOf() reads the same line: still in the cache
		if(std::ranges::all_of(text, isBlank)) continue;
		const std::size_t at = indentOf(line);
		indent = std::min(indent, at);
		commented = commented && text.compare(at, mark.size(), mark) == 0;
	}
	return {commented, indent};
}

void TextEditor::toggleComment(std::string_view prefix) {
	if(!editable() || prefix.empty()) return;
	clearCursors();
	const std::u32string mark = detail::fromUtf8(prefix);
	const auto [first, last] = selectedLines();
	// Comment out unless every non-blank line already starts with the prefix, at the smallest indentation
	const auto [commented, indent] = commentedAt(first, last, mark);
	if(indent == SIZE_MAX) return; // only blank lines
	beginEdit(Edit::Other);
	for(std::size_t line = first; line <= last; ++line) {
		const std::u32string& text = lines_[line];
		if(std::ranges::all_of(text, isBlank)) continue;
		if(commented) {
			const std::size_t at = indentOf(line);
			const std::size_t removed =
			    mark.size() + (text.size() > at + mark.size() && text[at + mark.size()] == U' ');
			erase({line, at}, {line, at + removed});
			for(Position* p : {&caret_, &anchor_}) shiftColumn(*p, line, at, -static_cast<long>(removed));
		} else {
			insert({line, indent}, mark + U" ");
			for(Position* p : {&caret_, &anchor_}) shiftColumn(*p, line, indent, static_cast<long>(mark.size() + 1));
		}
	}
	endEdit();
}

void TextEditor::replaceLines(std::size_t first, std::size_t last, const std::vector<std::u32string>& with,
                              Position anchor, Position caret) {
	std::u32string text;
	for(const std::u32string& line : with) text += (text.empty() && &line == &with.front() ? U"" : U"\n") + line;
	beginEdit(Edit::Other);
	erase({first, 0}, {last, lines_[last].size()});
	insert({first, 0}, text);
	setSelection(clamped(anchor), clamped(caret));
	endEdit();
}

bool TextEditor::lineCommand(std::string_view name) {
	/// @brief A command on the selected lines: its name and what it runs, given the first and last of them.
	struct Command {
		std::string_view label{};                                     ///< Its name.
		void (*run)(TextEditor&, std::size_t, std::size_t) = nullptr; ///< Runs it.
	};
	static constexpr std::array<Command, 8> commands{{
	    {"duplicateLines", [](TextEditor& editor, auto first, auto last) { editor.duplicateLines(first, last); }},
	    {"deleteLines", [](TextEditor& editor, auto first, auto last) { editor.deleteLines(first, last); }},
	    {"moveLinesUp", [](TextEditor& editor, auto first, auto last) { editor.moveLines(first, last, false); }},
	    {"moveLinesDown", [](TextEditor& editor, auto first, auto last) { editor.moveLines(first, last, true); }},
	    {"joinLines", [](TextEditor& editor, auto first, auto last) { editor.joinLines(first, last); }},
	    {"sortLines",
		 [](TextEditor& editor, auto first, auto last) { editor.rearrangeLines(first, last, "sortLines"); }},
	    {"reverseLines",
		 [](TextEditor& editor, auto first, auto last) { editor.rearrangeLines(first, last, "reverseLines"); }},
	    {"uniqueLines",
		 [](TextEditor& editor, auto first, auto last) { editor.rearrangeLines(first, last, "uniqueLines"); }},
	}};
	decltype(Command::run) run = nullptr;
	for(const Command& command : commands)
		if(command.label == name) run = command.run;
	if(run == nullptr) return false;
	if(!editable()) return true;
	clearCursors();
	const auto [first, last] = selectedLines();
	run(*this, first, last);
	return true;
}

std::vector<std::u32string> TextEditor::linesIn(std::size_t first, std::size_t last) const {
	std::vector<std::u32string> block;
	block.reserve(last - first + 1);
	for(std::size_t line = first; line <= last; ++line) block.push_back(lines_[line]);
	return block;
}

void TextEditor::duplicateLines(std::size_t first, std::size_t last) {
	std::vector<std::u32string> block = linesIn(first, last);
	const long size = static_cast<long>(block.size());
	const std::vector<std::u32string> again = linesIn(first, last); // a vector's own range can't be inserted in it
	block.insert(block.end(), again.begin(), again.end());
	replaceLines(first, last, block, movedBy(anchor_, size), movedBy(caret_, size));
}

void TextEditor::deleteLines(std::size_t first, std::size_t last) {
	beginEdit(Edit::Other);
	const std::size_t column = caret_.column;
	if(last + 1 < lines_.size()) erase({first, 0}, {last + 1, 0});
	else if(first > 0) erase({first - 1, lines_[first - 1].size()}, {last, lines_[last].size()});
	else erase({0, 0}, {last, lines_[last].size()});
	const std::size_t line = std::min(first, lines_.size() - 1);
	caret_ = anchor_ = {line, std::min(column, lines_[line].size())};
	endEdit();
}

void TextEditor::moveLines(std::size_t first, std::size_t last, bool down) {
	if(down ? last + 1 >= lines_.size() : first == 0) return;
	std::vector<std::u32string> block = linesIn(first, last);
	if(down) block.insert(block.begin(), lines_[last + 1]);
	else block.push_back(lines_[first - 1]);
	replaceLines(down ? first : first - 1, down ? last + 1 : last, block, movedBy(anchor_, down ? 1 : -1),
	             movedBy(caret_, down ? 1 : -1));
}

void TextEditor::joinLines(std::size_t first, std::size_t last) {
	if(first == last) ++last;
	if(last >= lines_.size()) return;
	std::u32string joined = lines_[first];
	std::size_t at = joined.size();
	for(std::size_t line = first + 1; line <= last; ++line) {
		const std::u32string& next = lines_[line];
		const std::size_t start = std::min(indentOf(line), next.size());
		while(!joined.empty() && isBlank(joined.back())) joined.pop_back();
		if(!joined.empty() && start < next.size()) joined += U' ';
		at = joined.size();
		joined += next.substr(start);
	}
	replaceLines(first, last, {joined}, {first, at}, {first, at});
}

void TextEditor::rearrangeLines(std::size_t first, std::size_t last, std::string_view how) {
	if(first == last) first = 0, last = lines_.size() - 1; // no lines selected: the whole text
	std::vector<std::u32string> block = linesIn(first, last);
	if(how == "sortLines") std::ranges::sort(block);
	else if(how == "reverseLines") std::ranges::reverse(block);
	else {
		std::set<std::u32string> seen;
		std::erase_if(block, [&seen](const std::u32string& line) { return !seen.insert(line).second; });
	}
	replaceLines(first, last, block, {first, 0}, {first + block.size() - 1, block.back().size()});
}

bool TextEditor::textCommand(std::string_view name) {
	static const std::set<std::string_view> names = {"upperCase", "lowerCase", "titleCase", "swapCase", "transpose"};
	if(!names.contains(name)) return false;
	if(!editable()) return true;
	forEachCursor(Edit::Other, [this, name] {
		if(name == "transpose") {
			// The characters around the caret (the two before it at the line's end); the caret moves past them
			const std::u32string& text = lines_[caret_.line];
			if(hasSelection() || text.size() < 2 || caret_.column == 0) return;
			const std::size_t at = std::min(caret_.column, text.size() - 1) - 1;
			const std::u32string swapped{text[at + 1], text[at]};
			erase({caret_.line, at}, {caret_.line, at + 2});
			caret_ = anchor_ = insert({caret_.line, at}, swapped);
			return;
		}
		if(!hasSelection()) { // the word at the caret
			const auto [start, end] = wordAround(lines_[caret_.line], caret_.column);
			anchor_ = {caret_.line, start};
			caret_ = {caret_.line, end};
		}
		const bool forward = anchor_ < caret_;
		const auto [from, to] = selection();
		const std::u32string text = convertCase(textIn(from, to), name);
		erase(from, to);
		const Position end = insert(from, text);
		anchor_ = forward ? from : end;
		caret_ = forward ? end : from;
	});
	return true;
}

} // namespace affresco
