#pragma once

/// @file
/// What the parts of a served program share (Serving.hpp).

#include "Serving.hpp"

#include <string>

namespace affresco::serving {

/// Where `:serve` puts a binding. @param program The program. @param name The binding.
/// @return Its path, or "" if it isn't served.
[[nodiscard]] std::string pathOf(const server::Program& program, const std::string& name);

} // namespace affresco::serving
