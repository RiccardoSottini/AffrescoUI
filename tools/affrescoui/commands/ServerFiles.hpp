#pragma once

/// @file
/// An app's server, for the commands that read one: where its files are, and its program.

#include <affresco/server/Program.hpp>

#include <filesystem>

namespace affresco::cli {

/// The server of an app. @param given The app's folder, its `app.lisp`, or the server's own entry file.
/// @return The entry file.
/// @throws FileProblem If the app says it has none.
[[nodiscard]] std::filesystem::path serverOf(const std::filesystem::path& given);

/// Reads a server, named by what its files hold. @param entry Its entry file. @return It.
/// @throws FileProblem With every error found.
[[nodiscard]] server::Program programOf(const std::filesystem::path& entry);

} // namespace affresco::cli
