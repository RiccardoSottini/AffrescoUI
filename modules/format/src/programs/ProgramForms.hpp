/// @file
/// @brief What the loop of a running program reads of a form and of a program's section, shared by evaluating and by
/// describing (ProgramEvaluate.cpp, ProgramDescribe.cpp).

#pragma once

#include "affresco/core/Json.hpp"

#include <string>
#include <string_view>

namespace affresco::format {

/// @brief The file of a program's section that holds a definition.
/// @param section The section.
/// @param name The definition's address.
/// @return The file; "" if none does.
[[nodiscard]] std::string fileHolding(const json& section, const std::string& name);

/// @brief The symbol a list form starts with.
/// @param text The form's text.
/// @return It; "" if it isn't a list or starts with no symbol.
[[nodiscard]] std::string headOf(std::string_view text);

/// @brief The address of a form that defines something.
/// @param form The form's text.
/// @return The address.
[[nodiscard]] std::string addressOf(const std::string& form);

} // namespace affresco::format
