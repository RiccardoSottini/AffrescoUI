#pragma once

/// @file
/// @brief format::patchUnder: what a run changed in the state, worked out only where it wrote.

#include <affresco/core/Json.hpp>

#include <cstddef>
#include <optional>
#include <span>
#include <string>

namespace affresco::format {

/// @brief The JSON Patch from one state to another, worked out only under the places that changed: exactly what
/// `json::diff(before, after)` gives, operation for operation and in its order, when nothing outside those places
/// differs, at a cost that follows the places and not the state.
///
/// The places are the ones marked since the last update (DocumentContext's pending changes); places that aren't of
/// the state ("/~v/...", "/~g/...") are passed over. When the places can't tell (one is the whole state or can't be
/// read, a list among their parents changed length or a value among them changed type: something outside them
/// changed), it gives std::nullopt, and the caller diffs the whole state.
/// @param before The state before.
/// @param after The state after.
/// @param places The places changed, as JSON Pointers.
/// @return The patch, or std::nullopt if the places can't tell.
[[nodiscard]] std::optional<json> patchUnder(const json& before, const json& after,
                                             std::span<const std::string> places);

/// @brief Test-only: nothing in a document, a revision, a channel or MCP reaches it.
namespace testing {
/// @brief How many patches patchUnder() has given (not std::nullopt) since the program started: a test checks that
/// a run took the short way.
/// @return The count.
[[nodiscard]] std::size_t patchesUnder() noexcept;
} // namespace testing

} // namespace affresco::format
