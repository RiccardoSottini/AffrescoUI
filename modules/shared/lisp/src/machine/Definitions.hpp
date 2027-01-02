#pragma once

/// @file
/// What reading a program and the machine agree on about the definition forms.

#include "machine/Objects.hpp"

#include <affresco/lisp/DefForms.hpp>

#include <string>
#include <string_view>
#include <utility>

namespace affresco::lisp {

struct Definition; // Machine.hpp

/// The owner of the language's own def-forms, each of which has build code of its own; every other module's are
/// built from what the table says of them (registeredInto()).
inline constexpr std::string_view languageOwner = "lisp";

/// Tells whether a word is the head of a definition form, in any kind of document: a def-form (DefForms.hpp).
/// @param word The word.
/// @return true if it is.
[[nodiscard]] bool isDefinitionWord(std::string_view word) noexcept;

/// Tells whether a word is the head of a form that joins something: `add-hook`, `remove-hook` or `advice`.
/// @param word The word.
/// @return true if it is.
[[nodiscard]] bool isExtensionWord(std::string_view word) noexcept;

/// A top-level form's kind (its head) and its address: the name it defines; `defkey ctrl+k` and
/// `add-hook after-save f` for the forms that define no name.
/// @param form The form.
/// @return The kind and the address.
/// @throws LispError If it has neither.
[[nodiscard]] std::pair<std::string, std::string> definitionAddress(const Value& form);

/// Tells whether a definition is code that other code calls by name: a function's or a view's.
/// @param definition It.
/// @return true if so.
[[nodiscard]] bool definesCode(const Definition& definition) noexcept;

/// A place, as an error names it.
/// @param place The place.
/// @return "killring.lisp: line 3, column 8".
[[nodiscard]] std::string describePlace(Place place);

} // namespace affresco::lisp
