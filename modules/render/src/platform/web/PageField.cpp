/// @file
/// platform::PageField: the focused text field, kept the same as the page's own.

#include "platform/web/PageField.hpp"

#include "affresco/render/TextArea.hpp"
#include "affresco/render/TextEditor.hpp"
#include "affresco/render/Window.hpp"
#include "detail/Utf8.hpp"
#include "window/Toolboxing.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace affresco::platform {

namespace {

constexpr std::size_t linesAround = 40;    ///< Lines of an editor held before and after the caret's.
constexpr std::size_t longestHeld = 8'000; ///< The most characters held: a screen reader reads a few lines on.
/// The most characters typed one by one: a longer text is pasted, and one of several lines.
constexpr std::size_t longestTyped = 400;
constexpr int shiftModifier = 0x0001; ///< Shift, in Mods::bits.
constexpr char32_t dot = U'\u2022';   ///< What a secret's characters are held as.

/// How many UTF-16 units a character takes.
/// @param character The character.
/// @return 2 past U+FFFF, else 1.
constexpr std::size_t units(char32_t character) noexcept { return character > 0xFFFF ? 2 : 1; }

/// A place in a text in UTF-16 units.
/// @param text The text.
/// @param at The place, in characters.
/// @return It.
std::size_t toUnits(std::u32string_view text, std::size_t at) noexcept {
	std::size_t count = 0;
	for(const char32_t character : text.substr(0, at)) count += units(character);
	return count;
}

/// A place in a text in characters.
/// @param text The text.
/// @param at The place, in UTF-16 units.
/// @return It; the text's end when it is past it.
std::size_t fromUnits(std::u32string_view text, std::size_t at) noexcept {
	std::size_t character = 0;
	for(std::size_t unit = 0; character < text.size() && unit < at; ++character) unit += units(text[character]);
	return character;
}

} // namespace

bool PageField::follow() {
	Panel* panel = window_->focusedPanel();
	area_ =
	    dynamic_cast<TextArea*>(panel); // asked again each time: another panel may have come at a gone one's address
	editor_ = dynamic_cast<TextEditor*>(panel);
	if(panel != panel_) {
		panel_ = panel;
		held_.clear();
		start_ = {};
	}
	return area_ || editor_;
}

bool PageField::isHere() const noexcept { return panel_ && window_->focusedPanel() == panel_; }

PageField::View PageField::view() {
	if(!isHere()) return {};
	std::pair<std::size_t, std::size_t> selection;
	if(area_) {
		held_ = detail::fromUtf8(area_->text());
		if(area_->secret()) held_.assign(held_.size(), dot);
		selection = {area_->allSelected() ? 0 : held_.size(), held_.size()}; // its caret is always at the end
	} else if(editor_) {
		selection = holdLines(*editor_);
	}
	return {
	    .text = detail::toUtf8(held_), .from = toUnits(held_, selection.first), .to = toUnits(held_, selection.second)};
}

// The first line held stays while the caret is among those held, so that the page's field isn't another text at each
// press of an arrow
std::pair<std::size_t, std::size_t> PageField::holdLines(const TextEditor& editor) {
	const TextModel& model = editor.model();
	const TextPosition caret = editor.caret();
	const bool among = caret.line >= start_.line && caret.line < start_.line + 2 * linesAround && start_.column == 0;
	if(!among) start_ = {.line = caret.line - std::min(caret.line, linesAround), .column = 0};
	const auto upTo = [&](std::size_t line) {
		const std::size_t last = std::min(line, model.lineCount() - 1);
		return TextPosition{.line = last, .column = model.lineLength(last)};
	};
	const auto read = [&](TextPosition to) { return detail::fromUtf8(model.textIn(start_, to)); };
	const std::size_t bytes = model.offsetOf(upTo(start_.line + 2 * linesAround)) - model.offsetOf(start_);
	if(bytes <= longestHeld) {
		held_ = read(upTo(start_.line + 2 * linesAround));
	} else { // long lines: only the caret's, and of a very long one what is around it
		constexpr std::size_t around = longestHeld / 2;
		start_ = {.line = caret.line, .column = caret.column - std::min(caret.column, around)};
		held_ = read({.line = caret.line, .column = std::min(model.lineLength(caret.line), caret.column + around)});
	}
	const auto offset = [&](TextPosition at) {
		if(at < start_) return std::size_t{0};
		std::size_t from = 0;
		for(std::size_t line = start_.line; line < at.line; ++line) {
			const std::size_t end = held_.find(U'\n', from);
			if(end == std::u32string::npos) return held_.size();
			from = end + 1;
		}
		return std::min(from + at.column - (at.line == start_.line ? start_.column : 0), held_.size());
	};
	const auto [first, last] = std::minmax({editor.anchor(), caret});
	return {offset(first), offset(last)};
}

TextPosition PageField::placeOf(std::size_t offset) const noexcept {
	TextPosition place = start_;
	for(const char32_t character : std::u32string_view(held_).substr(0, offset)) {
		if(character == U'\n') place = {.line = place.line + 1, .column = 0};
		else ++place.column;
	}
	return place;
}

void PageField::press(Key key, std::size_t times) {
	for(std::size_t i = 0; i < times && isHere(); ++i) {
		window_->routeKey({key, 0, Action::Press, {}});
		window_->routeKey({key, 0, Action::Release, {}});
	}
}

void PageField::enter(std::u32string_view text) {
	if(text.size() > longestTyped || (text.size() > 1 && text.find(U'\n') != std::u32string_view::npos)) {
		if(isHere()) window_->routePaste(detail::toUtf8(text));
		return;
	}
	for(const char32_t character : text) {
		if(!isHere()) return; // what was typed sent the focus elsewhere
		if(character == U'\n') press(Key::Enter);
		else window_->routeChar({character});
	}
}

void PageField::edited(std::string_view utf8, std::size_t caret) {
	if(!isHere()) return;
	const std::u32string after = detail::fromUtf8(utf8);
	// What is after the caret was there before: the edit ends at it
	const std::size_t end = fromUnits(after, caret);
	const std::size_t shorter = std::min(held_.size(), after.size());
	std::size_t kept = 0;
	while(kept < shorter && kept < after.size() - end &&
	      held_[held_.size() - 1 - kept] == after[after.size() - 1 - kept])
		++kept;
	std::size_t from = 0;
	while(from < shorter - kept && held_[from] == after[from]) ++from;
	const std::size_t to = held_.size() - kept;
	const std::u32string_view text = std::u32string_view(after).substr(from, after.size() - kept - from);
	if(from == to && text.empty()) return;
	if(area_) replaceInArea(from, after);
	else if(editor_) replaceInEditor(from, to, text);
}

// Its caret is always at the end: what follows an edit is typed again after it
void PageField::replaceInArea(std::size_t from, std::u32string_view after) {
	if(area_->allSelected()) { // the first character takes the whole text's place
		if(after.empty()) press(Key::Backspace);
		else enter(after);
		return;
	}
	const std::size_t removed = held_.size() - from;
	if(removed > longestTyped) {
		area_->selectAll();
		if(after.empty()) press(Key::Backspace);
		else window_->routePaste(detail::toUtf8(after));
		return;
	}
	press(Key::Backspace, removed);
	enter(after.substr(from));
}

void PageField::replaceInEditor(std::size_t from, std::size_t to, std::u32string_view text) {
	const TextPosition first = placeOf(from), last = placeOf(to);
	const TextPosition caret = editor_->caret();
	const auto [selected, selectedTo] = std::minmax({editor_->anchor(), caret});
	const bool nothing = selected == selectedTo;
	if(text.empty() && to == from + 1 && nothing && (caret == last || caret == first))
		return press(caret == last ? Key::Backspace : Key::Delete); // as the key does: a whole step of indentation, say
	if(!(selected == first && selectedTo == last)) editor_->selectRange(first, last);
	if(text.empty()) press(Key::Backspace);
	else enter(text);
}

void PageField::selected(std::size_t from, std::size_t to) {
	if(!isHere()) return;
	const std::size_t first = fromUnits(held_, from), last = fromUnits(held_, to);
	if(area_) {
		if(first == 0 && last == held_.size()) area_->selectAll(); // it selects all or nothing
	} else if(editor_) {
		const TextPosition start = placeOf(first), end = placeOf(last);
		const auto [was, wasTo] = std::minmax({editor_->anchor(), editor_->caret()});
		if(start != was || end != wasTo) editor_->selectRange(start, end);
	}
}

void PageField::undo(bool redo) {
	if(!isHere()) return;
	const Mods mods{detail::commandModifier | (redo ? shiftModifier : 0)};
	window_->routeKey({Key::Z, 0, Action::Press, mods});
	window_->routeKey({Key::Z, 0, Action::Release, mods});
}

} // namespace affresco::platform
