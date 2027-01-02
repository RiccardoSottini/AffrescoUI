#pragma once

/// @file
/// The small texts of HTTP: letters, words, lists.

#include <string>
#include <string_view>

namespace affresco::http {

/// A letter in lower case.
/// @param c The character.
/// @return It.
[[nodiscard]] constexpr char lower(char c) noexcept {
	return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}
/// A text in lower case.
/// @param text The text.
/// @return It.
[[nodiscard]] std::string lowered(std::string_view text);
/// A text without the spaces and tabs around it.
/// @param text The text.
/// @return It.
[[nodiscard]] std::string_view trimmed(std::string_view text);
/// Takes what comes before a separator off a text.
/// @param text The text; loses it, and the separator.
/// @param separator The separator.
/// @return It; the whole text if there is no separator.
std::string_view takeUntil(std::string_view& text, char separator);
/// Whether a list of words separated by commas has one, in any case.
/// @param list The list; what follows a ";" in a word is left out.
/// @param word The word, in lower case.
/// @return true if so.
[[nodiscard]] bool lists(std::string_view list, std::string_view word);
/// Whether a text is a token (RFC 9110): a header's or a cookie's name.
/// @param text The text.
/// @return true if so; false for an empty one.
[[nodiscard]] bool isToken(std::string_view text) noexcept;
/// Whether a character is a control character.
/// @param c The character.
/// @return true if so.
[[nodiscard]] constexpr bool isControl(char c) noexcept { return static_cast<unsigned char>(c) < 0x20 || c == 0x7F; }
/// Whether a text may be a header's value: no control character but a tab.
/// @param text The text.
/// @return true if so.
[[nodiscard]] bool isHeaderValue(std::string_view text) noexcept;
/// A hexadecimal digit's value.
/// @param c The digit.
/// @return It, or -1.
[[nodiscard]] int hexDigit(char c) noexcept;

} // namespace affresco::http
