#pragma once

/// @file
/// Moments: milliseconds since 1970 in the server, RFC 3339 where a person or GraphQL reads and writes them.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace affresco::server {

/// A moment as text. @param milliseconds It, since 1970 in UTC. @return `2027-01-15T19:30:00Z`, with `.250` only when
/// there are milliseconds.
[[nodiscard]] std::string momentText(std::int64_t milliseconds);
/// Reads a moment. @param text `2027-01-15T20:30:00.250+01:00`. @return It, or std::nullopt if it isn't one.
[[nodiscard]] std::optional<std::int64_t> momentOf(std::string_view text);

} // namespace affresco::server
