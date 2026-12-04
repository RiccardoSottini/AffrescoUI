#pragma once

/// @file
/// @brief A screen's includes (ScreenIncludes.cpp): each included file read, and merged into the screen.

#include "ScreenSources.hpp"
#include "affresco/core/Json.hpp"

#include <filesystem>
#include <span>
#include <string>

namespace affresco::detail {

/// @brief Merges a screen's "include" files into it (recursively, at most 8 deep): each section of an included file
/// comes first and the including file's entries win; root and window come from the including file. A file that
/// includes a file including it back gets that file's entries once. At most 1,024 files are read in all.
/// @param document The screen.
/// @param baseDirectory Where its include paths are resolved from.
/// @param migrated Set if one of them was written for version 1, and migrated (Migrate.hpp).
/// @param roots The folders every include must be in once links are resolved (an app's), or none for anywhere.
/// @param depth Includes inside includes so far.
/// @param sources Receives which file each entry came from (may be nullptr).
/// @param file The file this document is (for @p sources): its absolute path, or empty for the screen itself.
/// @throws ScreenError If an include can't be read, isn't a plain file of at most 16 MiB, or is outside @p roots.
void resolveIncludes(json& document, const std::filesystem::path& baseDirectory, bool& migrated,
                     std::span<const std::filesystem::path> roots = {}, int depth = 0, SourceMap* sources = nullptr,
                     const std::string& file = {});

} // namespace affresco::detail
