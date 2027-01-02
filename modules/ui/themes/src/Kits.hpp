/// @file
/// The themes' files made into one document: what the library holds. The build's own tool does it while the library
/// compiles (tool/kits.cpp), so that a program starts with the kits already built; a build that can't run a tool of
/// its own embeds the files, and the library does it as the program starts.

#pragma once

#include "Embedded.hpp"

#include <affresco/core/Json.hpp>

#include <span>

namespace affresco::themes {

/// Builds the themes' files into one document. A Lisp file is a program of `defcomponent` and `deftokens`, and all of
/// them are built together; a JSON file holds its "components" and "tokens" as written.
/// @param files The files, in the order a document's lookups see them.
/// @return `{"components": {...}, "tokens": {...}}`, each member by its name.
/// @throws DocumentError If a file is malformed or two define one name.
[[nodiscard]] json builtKits(std::span<const EmbeddedFile> files);

} // namespace affresco::themes
