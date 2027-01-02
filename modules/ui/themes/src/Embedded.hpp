/// @file
/// What the build puts into the library (Embed.cmake writes the bytes): the kits as one document, `kits.json`, which
/// the build's tool made of the themes' files, or those files where it can't run one (CMakeLists.txt).

#pragma once

#include <span>
#include <string_view>

namespace affresco::themes {

/// One embedded file.
struct EmbeddedFile {
	std::string_view path; ///< Its path in modules/ui/themes, e.g. "components/core.lisp"; or "kits.json".
	std::span<const unsigned char> bytes; ///< Its contents.
};

/// Every embedded file.
/// @return Them, in the order CMakeLists.txt lists them.
[[nodiscard]] std::span<const EmbeddedFile> embeddedFiles() noexcept;

} // namespace affresco::themes
