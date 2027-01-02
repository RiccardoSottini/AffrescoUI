#pragma once

/// @file
/// The contracts a screen's connections name (RFC 0009): each file read, and put where its path was, so that the
/// document alone says what its servers offer.

#include "affresco/core/Json.hpp"

#include <filesystem>
#include <span>

namespace affresco::detail {

/// Puts the contracts a document's connections name by a path ("../../contract/guest.contract.lisp") in place of the
/// paths. A path starts from the file that writes it. The file is one of the app's own, or of the app that has this one
/// as a client.
/// @param document The screen, or one of its files.
/// @param baseDirectory The folder it is in.
/// @param roots The folders the app's files are in, canonical; none for anywhere.
/// @throws ScreenError If a contract can't be read, isn't one, or is outside those folders.
void readContracts(json& document, const std::filesystem::path& baseDirectory,
                   std::span<const std::filesystem::path> roots);

} // namespace affresco::detail
