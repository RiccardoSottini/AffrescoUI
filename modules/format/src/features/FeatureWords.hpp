#pragma once

/// @file
/// @brief The words of a feature's program that its checks share (FeaturePrograms.cpp, FeatureReach.cpp,
/// FeatureExtensions.cpp): its own names, the place its problems name, and a definition's first word.

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace affresco::format::featurecode {

/// @brief Tells whether a list of names holds one.
/// @param names The names.
/// @param name The name.
/// @return true if it does.
template <std::size_t N> [[nodiscard]] bool among(const std::array<std::string_view, N>& names, std::string_view name) {
	return std::ranges::find(names, name) != names.end();
}

/// @brief Tells whether a name is inside a feature's namespace, with either separator.
/// @param name The name.
/// @param feature The feature.
/// @return true if it is `<feature>.<word>` or `<feature>-<word>`.
[[nodiscard]] bool ownName(std::string_view name, std::string_view feature);

/// @brief A feature program's place, as problems name it.
/// @param feature The feature.
/// @return "features.<feature>.provides.program".
[[nodiscard]] std::string programPlace(const std::string& feature);

/// @brief Tells whether a character ends a word of a program's text.
/// @param c The character.
/// @return true for a space, a bracket, a quote or a comment's start.
[[nodiscard]] bool endsWord(char c);

/// @brief The form a definition's text starts: the first word after its comments and its '('.
/// @param text The text.
/// @return The word ("defn"), or "".
[[nodiscard]] std::string headWord(std::string_view text);

} // namespace affresco::format::featurecode
