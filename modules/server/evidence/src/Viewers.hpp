#pragma once

/// @file
/// A viewer as evidence writes it down.

#include <affresco/server/Answer.hpp>

namespace affresco::evidence {

/// A viewer as JSON. @param viewer It. @return `{"id", "roles", "way", "names"}`, and `agent` if it has one.
[[nodiscard]] json viewerJson(const server::Viewer& viewer);
/// Reads one. @param written viewerJson()'s. @return It. @throws json::exception If it isn't one.
[[nodiscard]] server::Viewer viewerOf(const json& written);

} // namespace affresco::evidence
