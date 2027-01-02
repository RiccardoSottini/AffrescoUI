#pragma once

/// @file
/// The words of the language's namespaces written as plain words (Words.hpp): `ns` and what goes with it.

#include <array>
#include <string_view>

namespace affresco::notation {

/// The plain words of the language's namespace forms (modules/shared/lisp/reference/namespaces.md), as
/// std::to_array<std::string_view>({...}), the form the converter's drafts read; Words.hpp's isLanguageWord()
/// reads it too.
inline constexpr auto namespacesWords = std::to_array<std::string_view>({"ns"});

} // namespace affresco::notation
