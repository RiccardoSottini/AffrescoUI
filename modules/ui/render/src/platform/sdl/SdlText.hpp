#pragma once

/// @file
/// platform::sdl::TextComposer: what an input method is composing, and what it commits, as the characters and
/// Backspace presses that would have typed them: how the browser build does it too, so every field shows a composition
/// in its place without knowing of it. No SDL and no window in it (tests/unit/sdl_platform.cpp).

#include <cstddef>
#include <string>
#include <string_view>

namespace affresco::platform::sdl {

/// What turns one text just before the caret into another.
struct TextEdit {
	std::size_t deleted = 0; ///< Characters to delete before the caret, first.
	std::u32string typed;    ///< Then the characters to type.

	/// Equal when every member is equal.
	friend bool operator==(const TextEdit&, const TextEdit&) = default;
};

/// The text being composed in the field with the focus.
class TextComposer {
public:
	/// The input method changed what it composes.
	/// @param utf8 All of it now; empty when it was given up.
	/// @return What shows it in place of what was shown.
	[[nodiscard]] TextEdit compose(std::string_view utf8);
	/// The input method, or a key, typed a text for good: it takes the place of what was composed.
	/// @param utf8 The text.
	/// @return What shows it.
	[[nodiscard]] TextEdit commit(std::string_view utf8);
	/// Forgets the composition, leaving what is shown as it is: another field has the focus.
	void reset() noexcept { shown_.clear(); }
	/// Whether something is being composed.
	[[nodiscard]] bool composing() const noexcept { return !shown_.empty(); }

private:
	/// What turns the composition shown into another text.
	/// @param text The text.
	/// @return The change.
	[[nodiscard]] TextEdit to(const std::u32string& text) const;

	std::u32string shown_; ///< What was typed of the composition so far.
};

/// A text's characters, but control ones: those come as keys.
/// @param utf8 The text; bytes that aren't UTF-8 give U+FFFD.
/// @return Its code points.
[[nodiscard]] std::u32string typedCharacters(std::string_view utf8);

} // namespace affresco::platform::sdl
