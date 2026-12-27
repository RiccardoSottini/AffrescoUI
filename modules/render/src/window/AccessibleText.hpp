#pragma once

/// @file
/// The texts of the accessibility tree: names without the glyphs that are only pictures, and values cut to a length.

#include <cstddef>
#include <string>
#include <string_view>

namespace affresco::detail {

/// A text as it is read aloud: without the characters fonts draw icons with (Unicode's private use areas), and cut to
/// a kilobyte.
/// @param utf8 The text.
/// @return It, its ends trimmed when something was left out.
[[nodiscard]] std::string spokenText(std::string_view utf8);

/// A text field's text as its value: cut to maxAccessibleText bytes, at a code point's start.
/// @param utf8 The text.
/// @return It, or its beginning.
[[nodiscard]] std::string cappedText(std::string utf8);

/// How many code points a text has.
/// @param utf8 The text.
/// @return The count.
[[nodiscard]] std::size_t codePoints(std::string_view utf8) noexcept;

} // namespace affresco::detail
