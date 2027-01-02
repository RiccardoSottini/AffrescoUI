#pragma once

/// @file
/// The adapter for AWS: its products by name.

#include "affresco/infrastructure/Products.hpp"

namespace affresco::infrastructure {

/// It. @return The one there is.
[[nodiscard]] const Adapter& awsAdapter() noexcept;

} // namespace affresco::infrastructure
