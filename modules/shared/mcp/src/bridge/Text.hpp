#pragma once

/// @file
/// Text the bridge writes for an agent or its log: values in a few words, and what people or peers wrote kept on one
/// line, so it can't start a line of its own nor send escape sequences to a terminal.

#include <affresco/core/Json.hpp>

#include <cstddef>
#include <string>
#include <string_view>

namespace affresco::mcp {

/// The characters of a description, a default or a value shown, the rest cut with "…".
inline constexpr std::size_t maxShown = 200;

/// Writes text on one line: a backslash and the characters that aren't printable are escaped, as the host's log does.
/// @param text The text (UTF-8).
/// @return It.
[[nodiscard]] std::string printable(std::string_view text);
/// Writes a value in a message: a text as itself, anything else as JSON ("None" for nothing).
/// @param value The value.
/// @return It.
[[nodiscard]] std::string plain(const json& value);
/// Writes a value as plain() on one line, as printable().
/// @param value The value.
/// @return It.
[[nodiscard]] std::string printable(const json& value);
/// Cuts text to maxShown characters, on one line as printable().
/// @param text The text.
/// @return It.
[[nodiscard]] std::string shortened(std::string_view text);
/// Writes compact JSON in ASCII, other characters escaped.
/// @param value The value.
/// @return It.
[[nodiscard]] std::string asciiJson(const json& value);
/// Writes JSON in ASCII on one line, a space after each comma and colon.
/// @param value The value.
/// @return It.
[[nodiscard]] std::string spacedJson(const json& value);
/// Counts characters.
/// @param text UTF-8 text.
/// @return How many code points it has.
[[nodiscard]] std::size_t characterCount(std::string_view text) noexcept;

/// Reads a member that may be missing.
/// @param value Any value.
/// @param key The member.
/// @return It, or null if there is none or the value isn't an object.
[[nodiscard]] const json& member(const json& value, std::string_view key);
/// Reads a member that should be text.
/// @param value Any value.
/// @param key The member.
/// @return Its text, or "" if it isn't one.
[[nodiscard]] std::string textMember(const json& value, std::string_view key);
/// Tells whether a value says something: not null, false, 0, "" nor an empty list or object.
/// @param value The value.
/// @return Whether it does.
[[nodiscard]] bool truthy(const json& value);

} // namespace affresco::mcp
