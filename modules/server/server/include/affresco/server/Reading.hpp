#pragma once

/// @file
/// What reading a server's files and loading its document share: files' names, `ns` forms and definitions' texts.

#include <affresco/server/Forms.hpp>

#include <string>
#include <utility>
#include <vector>

namespace affresco::server {

/// A file's area and name. @param file `menu/rules.lisp`. @return `menu` and `rules.lisp`; "" for the server's folder.
[[nodiscard]] std::pair<std::string, std::string> areaAndName(const std::string& file);

/// What an `ns` form says.
struct NamespaceParts {
	std::string name;           ///< `shop.server.menu.rules`.
	std::vector<Form> required; ///< The names it requires, an area's folder or a file.
	std::vector<Form> named;    ///< Those with `:as` or `:refer`, whole.
};

/// Reads an `ns` form. @param form The form. @return What it says.
[[nodiscard]] NamespaceParts namespaceParts(const Form& form);

/// A file's definitions as the document keeps them: `ns` first, with what the file says of itself above it.
/// @param text The file. @param file Its name. @return Names and texts, in the order written.
[[nodiscard]] std::vector<std::pair<std::string, std::string>> sourcesOf(const std::string& text,
                                                                         const std::string& file);

} // namespace affresco::server
