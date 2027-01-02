/// @file
/// TextArea (TextArea.hpp): typing, pasting, keys and selection in a single-line input, and drawing it.

#include "affresco/render/TextArea.hpp"
#include "affresco/render/Accessibility.hpp"
#include "affresco/render/Painter.hpp"
#include "affresco/render/Window.hpp"

#include "affresco/core/Utf8.hpp"
#include "window/AccessibleText.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace affresco {

namespace {

/// Whether a character is an ASCII digit.
/// @param codepoint The character.
/// @return true for 0 to 9.
constexpr bool isDigit(char32_t codepoint) noexcept { return codepoint >= U'0' && codepoint <= U'9'; }

/// Whether a character is a letter: an ASCII one, or any past Latin-1's symbols that isn't punctuation we
/// know (the general and CJK punctuation, the arrows, the symbols and the box drawing).
/// @param codepoint The character.
/// @return true if it counts as a letter.
constexpr bool isLetter(char32_t codepoint) noexcept {
	const bool asciiLetter = (codepoint >= U'a' && codepoint <= U'z') || (codepoint >= U'A' && codepoint <= U'Z');
	if(asciiLetter) return true;
	if(codepoint < 0xC0 || codepoint == 0xD7 || codepoint == 0xF7) return false;
	return (codepoint < 0x2000 || codepoint > 0x2BFF) && (codepoint < 0x3000 || codepoint > 0x303F);
}

/// Whether a key event pastes: V with Command or Control, pressed or repeated.
/// @param event The event.
/// @return true if it pastes.
bool isPaste(const KeyEvent& event) noexcept {
	return event.key == Key::V && event.action != Action::Release && (event.mods.super() || event.mods.control());
}

/// Whether a key event holds Command or Control, pressed or repeated.
/// @param event The event.
/// @param key The key.
/// @return true for that key with Command or Control.
bool isShortcut(const KeyEvent& event, Key key) noexcept {
	return event.key == key && event.action != Action::Release && (event.mods.super() || event.mods.control());
}

/// Clipboard text as one line: its line breaks and tabs become spaces.
/// @param utf8 The text.
/// @return The line.
std::u32string pastedLine(std::string_view utf8) {
	std::u32string pasted = detail::fromUtf8(utf8);
	std::ranges::replace(pasted, U'\n', U' ');
	std::ranges::replace(pasted, U'\r', U' ');
	std::ranges::replace(pasted, U'\t', U' ');
	return pasted;
}

/// Whether a key moves the caret (arrows, Home, End).
/// @param key The key.
/// @return true for a caret key.
bool isCaretKey(Key key) noexcept {
	return key == Key::Left || key == Key::Right || key == Key::Up || key == Key::Down || key == Key::Home ||
	       key == Key::End;
}

/// Whether a key clears selected text: Backspace, Delete, cut (never in a secret field) or paste.
/// @param event The key.
/// @param secret Whether the field is secret.
/// @return true when it clears the selection's text.
bool clearsSelection(const KeyEvent& event, bool secret) noexcept {
	return (event.key == Key::Backspace || event.key == Key::Delete || isShortcut(event, Key::X) || isPaste(event)) &&
	       (!secret || event.key != Key::X);
}

} // namespace

TextArea::TextArea() {
	setColor(colors::white);
	setCursor(Cursor::IBeam);
}

void TextArea::clear() noexcept {
	text_.clear();
	allSelected_ = false;
	invalidate();
}

void TextArea::selectAll() {
	if(text_.empty() || allSelected_) return;
	allSelected_ = true;
	invalidatePaint();
}

void TextArea::setPlaceholder(std::string_view utf8) {
	placeholder_ = detail::fromUtf8(utf8);
	invalidate();
}

std::string TextArea::placeholder() const { return detail::toUtf8(placeholder_); }

void TextArea::setPlaceholderColor(Color color) { setLook(placeholderColor_, color); }

void TextArea::setSecret(bool secret) {
	if(secret_ == secret) return;
	secret_ = secret;
	invalidate();
}

bool TextArea::accepts(char32_t codepoint) const noexcept {
	switch(accept_) {
	case Accept::Any:
		return true;
	case Accept::Digits:
		return isDigit(codepoint);
	case Accept::Letters:
		return isLetter(codepoint);
	case Accept::Alphanumeric:
		return isDigit(codepoint) || isLetter(codepoint);
	}
	return true;
}

bool TextArea::insert(std::u32string_view added) {
	bool changed = false;
	for(const char32_t codepoint : added) {
		if(maxLength_ != 0 && text_.size() >= maxLength_) break;
		if(!accepts(codepoint)) continue;
		text_.push_back(codepoint);
		changed = true;
	}
	if(changed) invalidate();
	return changed;
}

bool TextArea::insertText(std::string_view utf8) {
	const bool replaced = allSelected_ && !text_.empty(); // typing replaces the selected text
	if(replaced) clear();
	if(!insert(detail::fromUtf8(utf8)) && !replaced) return false;
	onTextChanged(text());
	return true;
}

std::string TextArea::removeLast(std::size_t count) {
	count = std::min(count, text_.size());
	if(count == 0) return "";
	std::string removed = detail::toUtf8(std::u32string_view(text_).substr(text_.size() - count));
	text_.resize(text_.size() - count);
	invalidate();
	onTextChanged(text());
	return removed;
}

std::u32string TextArea::shownText() const { return secret_ ? std::u32string(text_.size(), U'\u2022') : text_; }

void TextArea::reportKey() {
	typedNow_ = !secret_ && window() && window()->routingOwnPress();
	onTextChanged(text());
	typedNow_ = false;
}

bool TextArea::selectionKey(const KeyEvent& event) {
	const bool copy = isShortcut(event, Key::C) || isShortcut(event, Key::X);
	if(copy && !secret_ && window()) window()->setClipboardText(text()); // a secret is never copied
	if(!clearsSelection(event, secret_)) {
		// A caret key leaves the selection; a letter's key comes before its character, which replaces it
		if(isCaretKey(event.key)) {
			allSelected_ = false;
			invalidatePaint();
		}
		return copy;
	}
	text_.clear();
	allSelected_ = false;
	invalidate();
	if(isPaste(event)) {
		if(window()) insert(pastedLine(window()->clipboardText()));
		onTextChanged(text());
	} else {
		reportKey();
	}
	return true;
}

void TextArea::keyEvent(const KeyEvent& event) {
	if(secret_ && event.key == Key::C) return; // a secret is never copied
	Label::keyEvent(event);                    // first: a binding that runs for the key keeps it from the text
	if(event.action == Action::Release || (window() && window()->keyTaken())) return;

	if(isShortcut(event, Key::A)) return selectAll();
	if(allSelected_ && selectionKey(event)) return;

	if(event.key == Key::Backspace && !text_.empty()) {
		text_.pop_back();
		invalidate();
		reportKey();
	}

	if(isPaste(event) && window() && insert(pastedLine(window()->clipboardText()))) onTextChanged(text());
}

void TextArea::charEvent(const CharEvent& event) {
	if(allSelected_ && accepts(event.codepoint)) { // typing replaces the selected text
		text_.clear();
		allSelected_ = false;
		invalidate();
		insert(std::u32string_view(&event.codepoint, 1));
		reportKey();
	} else if(insert(std::u32string_view(&event.codepoint, 1))) {
		reportKey();
	}

	Label::charEvent(event);
}

void TextArea::mouseButtonEvent(const MouseButtonEvent& event) {
	if(allSelected_ && event.action == Action::Press) { // a click places the caret, leaving the selection
		allSelected_ = false;
		invalidatePaint();
	}

	Label::mouseButtonEvent(event);
}

void TextArea::focusEvent(bool focused) {
	invalidatePaint(); // caret appears/disappears
	if(!focused) allSelected_ = false;

	Label::focusEvent(focused);
}

void TextArea::describeElement(AccessibleNode& node) const {
	node.entry = textEntry();
	node.placeholder = detail::spokenText(placeholder());
	if(!secret_) node.value = detail::cappedText(text());
	const std::size_t length = detail::codePoints(node.value);
	node.selection = std::pair{allSelected_ ? std::size_t{0} : length, length}; // the caret is always at the end
}

void TextArea::paint(Painter& painter) const {
	Panel::paint(painter); // NOLINT(bugprone-parent-virtual-call): it draws its own lines, not Label's text

	const Font* f = font();
	if(!f) return;

	const Rect content = contentRect();
	const float baseline = std::round(content.top + (content.height() - f->lineHeight()) / 2.0f + f->ascent());

	if(text_.empty()) {
		if(!placeholder_.empty())
			painter.drawText(*f, placeholder_, {std::round(content.left), baseline}, placeholderColor_);
	} else {
		// Keep the end of the text (where typing happens) visible
		const std::u32string shown = shownText();
		const float width = f->measure(shown);
		const float left = std::round(content.left + std::min(0.0f, content.width() - width - 2.0f));
		if(allSelected_ && hasFocus())
			painter.fillRect({std::max(left, content.left), baseline - f->ascent(),
			                  std::min(left + width, content.right), baseline - f->ascent() + f->lineHeight()},
			                 selectionColor());
		painter.drawText(*f, shown, {left, baseline}, textColor());
	}

	if(hasFocus()) {
		const float caretX = std::round(std::min(content.left + f->measure(shownText()) + 1.0f, content.right - 2.0f));
		painter.fillRect({caretX, baseline - f->ascent(), caretX + 2.0f, baseline - f->ascent() + f->lineHeight()},
		                 textColor());
	}
}

} // namespace affresco
