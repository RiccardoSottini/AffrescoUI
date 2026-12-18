#pragma once

/// @file
/// format::checkFormsSection(), formNode(): the "forms" section, other roots of the same screen, each shown in place
/// of "root" when its "when" holds or when it is chosen.

#include "affresco/core/Json.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace affresco::format {

/// The most forms a document has.
inline constexpr std::size_t mostForms = 16;
/// The most bytes of a form's name.
inline constexpr std::size_t mostFormNameBytes = 64;
/// The name of the form "root" is: shown when no other form is.
inline constexpr std::string_view fullForm = "full";
/// What unpins a form: the forms are chosen by their "when" again.
inline constexpr std::string_view automaticForm = "auto";

/// Whether a text can name a form: an identifier (a letter or '_', then letters, digits and '_') of at most
/// mostFormNameBytes bytes, neither fullForm nor automaticForm.
/// @param name The text.
/// @return true if it can.
[[nodiscard]] bool validFormName(std::string_view name) noexcept;

/// Checks the "forms" section, each name an object with a "node" and maybe a "when" and a "note": at most mostForms of
/// them, each name valid (validFormName()), each node an object and each "when" and "note" a text.
/// @param value The section's value.
/// @param name The section's name, its place for errors.
/// @throws DocumentError If it is malformed; what() names the place ("forms.mini.when").
void checkFormsSection(const json& value, const std::string& name);

/// A document's forms, as written.
/// @param document The document.
/// @return The "forms" object, or nullptr if the document has none (or it is empty or not an object).
[[nodiscard]] const json* formsOf(const json& document) noexcept;

/// A form's root node.
/// @param document The document.
/// @param name The form's name.
/// @return Its "node", or nullptr if the document has no such form or the form no node.
[[nodiscard]] const json* formNode(const json& document, std::string_view name) noexcept;

} // namespace affresco::format
