#pragma once

/// @file
/// TextArea: a single-line text input.

#include "affresco/render/Label.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace affresco {

/// A single-line text input: collects what is typed while it has focus (click it to focus it).
///
/// Shows a placeholder when empty and a caret when focused, and scrolls so the end of the text stays visible.
/// Backspace deletes; Cmd+V / Ctrl+V pastes, with line breaks and tabs turned into spaces. Cmd+A / Ctrl+A selects the
/// whole text: typing or pasting then replaces it, Backspace or Delete clears it, Cmd+C copies and Cmd+X cuts it.
class TextArea : public Label {
public:
	/// An empty input with a white background and an I-beam cursor.
	TextArea();

	/// Empties the text, without firing onTextChanged.
	void clear() noexcept;

	/// Sets the text shown while empty.
	/// @param utf8 UTF-8 text.
	void setPlaceholder(std::string_view utf8);
	/// The text shown while empty.
	/// @return It, UTF-8.
	[[nodiscard]] std::string placeholder() const;

	/// Sets the placeholder's colour.
	/// @param color The colour.
	void setPlaceholderColor(Color color);
	/// The placeholder's colour.
	[[nodiscard]] Color placeholderColor() const noexcept { return placeholderColor_; }

	/// Which characters typing and pasting may add.
	enum class Accept : std::uint8_t {
		Any,          ///< Every character.
		Digits,       ///< 0 to 9.
		Letters,      ///< Letters of any script.
		Alphanumeric, ///< Letters and digits.
	};
	/// Hides the text behind one dot per character, for passwords; assistive technology gets no value.
	/// @param secret Whether to hide it.
	void setSecret(bool secret);
	/// Whether the text is hidden.
	/// @return See setSecret().
	[[nodiscard]] bool secret() const noexcept { return secret_; }
	/// Limits how many characters typing and pasting may give the text (0: no limit).
	/// @param length The most characters.
	void setMaxLength(std::size_t length) noexcept { maxLength_ = length; }
	/// The most characters, 0 for no limit.
	/// @return See setMaxLength().
	[[nodiscard]] std::size_t maxLength() const noexcept { return maxLength_; }
	/// Limits which characters typing and pasting may add.
	/// @param accept The characters.
	void setAccept(Accept accept) noexcept { accept_ = accept; }
	/// Whether typing or pasting may add a character.
	/// @param codepoint The character.
	/// @return True if setAccept() lets it in.
	[[nodiscard]] bool accepts(char32_t codepoint) const noexcept;
	/// Adds text at the end as typing would (keeping the characters accepted and within the most; replacing
	/// the whole text when it is selected), firing onTextChanged if it changed: what a script types.
	/// @param utf8 UTF-8 text.
	/// @return Whether the text changed.
	bool insertText(std::string_view utf8);
	/// Removes the last characters, firing onTextChanged if it changed.
	/// @param count How many (at most all of them).
	/// @return The text removed, as UTF-8.
	std::string removeLast(std::size_t count);

	/// Whether the whole text is selected (Cmd+A / Ctrl+A), so that typing replaces it.
	/// @return See selectAll().
	[[nodiscard]] bool allSelected() const noexcept { return allSelected_; }
	/// Selects the whole text, as Cmd+A / Ctrl+A does (nothing when it is empty).
	void selectAll();

	/// @copydoc affresco::Panel::takeTyped
	[[nodiscard]] bool takeTyped() noexcept override { return std::exchange(typedNow_, false); }

	/// An on-screen keyboard types a line into it, digits, or a password.
	/// @return Which.
	[[nodiscard]] TextEntry textEntry() const noexcept override {
		if(secret_) return TextEntry::Password;
		return accept_ == Accept::Digits ? TextEntry::Number : TextEntry::Line;
	}
	/// Its role when none was given.
	/// @return "textbox".
	[[nodiscard]] std::string_view impliedRole() const noexcept override { return "textbox"; }
	/// Adds its text (none when it is secret), placeholder and selection to its element.
	/// @param node The element.
	void describeElement(AccessibleNode& node) const override;

	Signal<const std::string&> onTextChanged; ///< The user edited the text (not setText() or clear()); UTF-8.

protected:
	/// Adds typed or pasted characters, keeping those accepted and within the most characters.
	/// @param added The characters.
	/// @return Whether the text changed.
	bool insert(std::u32string_view added);
	/// The characters painted: the text, or one dot per character when secret.
	/// @return The shown text.
	[[nodiscard]] std::u32string shownText() const;

	void keyEvent(const KeyEvent& event) override;
	void charEvent(const CharEvent& event) override;
	void mouseButtonEvent(const MouseButtonEvent& event) override;
	void focusEvent(bool focused) override;
	void paint(Painter& painter) const override;

private:
	/// Reports what a key of the person's changed: as typing, unless the field is a secret or the key was pressed
	/// for the screen.
	void reportKey();
	/// Handles a key while the whole text is selected: copy, cut, clear or replace by a paste.
	/// @param event The key, pressed or repeated.
	/// @return Whether the key was used.
	bool selectionKey(const KeyEvent& event);

	std::u32string placeholder_;             ///< See setPlaceholder().
	Color placeholderColor_ = colors::muted; ///< See setPlaceholderColor().
	bool secret_ = false;                    ///< See setSecret().
	std::size_t maxLength_ = 0;              ///< See setMaxLength().
	Accept accept_ = Accept::Any;            ///< See setAccept().
	bool typedNow_ = false;                  ///< What onTextChanged reports now is the person's typing.
	bool allSelected_ = false;               ///< See allSelected().
};

} // namespace affresco
