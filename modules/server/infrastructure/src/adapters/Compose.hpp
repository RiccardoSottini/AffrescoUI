#pragma once

/// @file
/// The adapter for containers on a machine of one's own: a Compose file.

#include "affresco/infrastructure/Products.hpp"

namespace affresco::infrastructure {

/// It. @return The one there is.
[[nodiscard]] const Adapter& composeAdapter() noexcept;

} // namespace affresco::infrastructure
