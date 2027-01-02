#pragma once

/// @file
/// The command a container of a server runs, for the adapters that write one.

#include "affresco/infrastructure/Infrastructure.hpp"

#include <affresco/core/Json.hpp>

namespace affresco::infrastructure {

/// The command: `serve /app --infrastructure container --process all`, and what the server asks a person to allow. Here
/// that person is whoever writes the files and applies them: listening to the other machines of the container's
/// network, and the folders that the infrastructure names outside the app's, which in a container are its own.
/// @param infrastructure The infrastructure. @param process The process. @return It, a list of texts.
[[nodiscard]] json commandOf(const Infrastructure& infrastructure, const Process& process);

} // namespace affresco::infrastructure
