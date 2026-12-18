#pragma once

/// @file
/// The state paths wires read and write (WireRevision.cpp, WireLinks.cpp), only ever a plain path like `state.search`
/// and never an expression, so that a wire's revision can't write anything but a state.

#include <string_view>

namespace affresco::format::wires {

/// Tells whether a text is a plain state path: "state." then names of letters, digits and underscores, joined by dots.
/// @param path The text.
/// @return true for "state.search", "state.filters.text"; false for an expression or anything else.
[[nodiscard]] bool plainStatePath(std::string_view path);

/// The state path a `filter` reads, when it is only that path in braces (`"{{state.search}}"`).
/// @param filter The filter as written.
/// @return The path ("state.search"), or empty if the filter is anything else.
[[nodiscard]] std::string_view filteredPath(std::string_view filter);

} // namespace affresco::format::wires
