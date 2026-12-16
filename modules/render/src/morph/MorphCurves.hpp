#pragma once

/// @file
/// Morph's curves: how a tween's progress follows time, in closed form, so every frame is exact and a morph ends
/// on time.

#include "affresco/render/Morph.hpp"

#include <algorithm>
#include <cmath>

namespace affresco::detail {

/// The overshoot constant of the `settle` curve: about 4% past the end (see easeSettle()).
inline constexpr double settleOvershoot = 1.04;

/// The `settle` curve: an ease-out that passes the end by about 4%, then comes back to it.
///
/// With u = t - 1, c1 = settleOvershoot and c3 = c1 + 1: f(t) = 1 + c3 u^3 + c1 u^2. So f(0) = 1 - c3 + c1 = 0 and
/// f(1) = 1 exactly, with f'(1) = 0. f'(t) = u (3 c3 u + 2 c1) is 0 at u = -2 c1 / (3 c3), the peak, where
/// f = 1 + 4 c1^3 / (27 c3^2) = 1.040; it rises before the peak and falls monotonically to 1 after it.
/// @param t Progress, 0 to 1.
/// @return The eased progress: 0 at 0, 1 at 1, at most about 1.04 between.
[[nodiscard]] inline double easeSettle(double t) noexcept {
	constexpr double c1 = settleOvershoot;
	constexpr double c3 = c1 + 1.0;
	const double u = t - 1.0;
	return 1.0 + c3 * u * u * u + c1 * u * u;
}

/// Eases a tween's progress as a curve says: the same `out`, `inOut` and `linear` curves as a screen's animations.
/// @param easing The curve.
/// @param t Progress; clamped to 0 to 1.
/// @return The eased progress; 0 at 0 and 1 at 1.
[[nodiscard]] inline double ease(MorphEasing easing, double t) noexcept {
	t = std::clamp(t, 0.0, 1.0);
	switch(easing) {
	case MorphEasing::Settle:
		return easeSettle(t);
	case MorphEasing::Out:
		return 1.0 - std::pow(1.0 - t, 3.0);
	case MorphEasing::InOut:
		return t < 0.5 ? 4.0 * t * t * t : 1.0 - std::pow(-2.0 * t + 2.0, 3.0) / 2.0;
	case MorphEasing::Linear:
		break;
	}
	return t;
}

} // namespace affresco::detail
