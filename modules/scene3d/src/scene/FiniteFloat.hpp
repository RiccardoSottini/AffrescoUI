/// @file
/// @brief The one reader of a scene's JSON numbers as floats: finite, and within a float's range. Private to scene3d.

#pragma once

#include "affresco/core/Json.hpp"

#include <cmath>
#include <limits>
#include <optional>

namespace affresco::scene3d::detail {

/// @brief A JSON number as a float, if it is one a float holds: not NaN, not infinite, and no larger in magnitude
/// than the largest float (1e39 would become infinite).
/// @param value The value.
/// @return The float, or nothing.
[[nodiscard]] inline std::optional<float> finiteFloat(const json& value) {
	if(!value.is_number()) return std::nullopt;
	if(!(std::abs(value.get<double>()) <= static_cast<double>(std::numeric_limits<float>::max()))) return std::nullopt;
	return value.get<float>();
}

} // namespace affresco::scene3d::detail
