#pragma once

/// @file
/// Lengths of time as an infrastructure writes them: `"30s"`, `"7d"`.

#include <cstdint>
#include <optional>
#include <string_view>

namespace affresco::infrastructure {

/// Reads a length of time: a whole number and `s`, `m`, `h` or `d`, a hundred years at most.
/// @param text The text. @return It in ms, or std::nullopt if it isn't one.
[[nodiscard]] std::optional<std::int64_t> millisecondsOf(std::string_view text);

/// Reads a moment: `2027-01-15T19:30:00Z`. @param text The text. @return It in ms since 1970, or std::nullopt.
[[nodiscard]] std::optional<std::int64_t> momentOf(std::string_view text);

} // namespace affresco::infrastructure
