#pragma once

/// @file
/// Whether git tracks a file, read from the repository's index: git itself need not be there.

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::infrastructure {

/// The paths an index lists. @param index Its bytes. @param hashBytes The size of a hash: 20, or 32.
/// @return They, from the repository's root; std::nullopt if it isn't an index of that size.
[[nodiscard]] std::optional<std::vector<std::string>> pathsOfIndex(std::string_view index, std::size_t hashBytes);

/// Whether git tracks a file. @param file The file. @return It; std::nullopt if there is a repository and its index
/// can't be read.
[[nodiscard]] std::optional<bool> isTracked(const std::filesystem::path& file);

} // namespace affresco::infrastructure
