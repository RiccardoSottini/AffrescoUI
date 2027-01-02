#pragma once

/// @file
/// Where a server's secrets are read from. A value is never in an error, a log or a document.

#include <affresco/core/Json.hpp>

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace affresco::infrastructure {

/// Gives a secret's value, by its name. Safe on any thread.
using Secrets = std::function<std::optional<std::string>(const std::string& name)>;

/// Opens an infrastructure's secrets.
/// @param where Its `:secrets`: `{"type": "file", "value": ".secrets.lisp"}`, `files` or `store`; null for the memory
/// infrastructure, where each secret has a value made of its name.
/// @param app The app's folder.
/// @param mayLeadTo Whether a file may be read, once its links are followed: where the infrastructure may lead. It is
/// asked about each file of a folder of secrets as it is read, on whatever thread that is.
/// @return What gives them.
/// @throws DocumentError If the file can be read by others, git tracks it, or it isn't a map of names to texts.
[[nodiscard]] Secrets openSecrets(const json& where, const std::filesystem::path& app,
                                  std::function<bool(const std::filesystem::path& file)> mayLeadTo);

} // namespace affresco::infrastructure
