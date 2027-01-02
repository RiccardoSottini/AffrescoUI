#pragma once

/// @file
/// An app's server, for the commands that read one: where its files are, and its program.

#include <affresco/server/Program.hpp>

#include <filesystem>
#include <vector>

namespace affresco::cli {

/// The server of an app. @param given The app's folder, its `app.lisp`, or the server's own entry file.
/// @return The entry file.
/// @throws FileProblem If the app says it has none.
[[nodiscard]] std::filesystem::path serverOf(const std::filesystem::path& given);

/// Reads a server, named by what its files hold. @param entry Its entry file. @return It.
/// @throws FileProblem With every error found.
[[nodiscard]] server::Program programOf(const std::filesystem::path& entry);

/// What is wrong with a server, and what is allowed and seldom meant. @param entry Its entry file.
/// @return Every error and warning; empty if there is none.
[[nodiscard]] std::vector<server::Finding> findingsOf(const std::filesystem::path& entry);

} // namespace affresco::cli
