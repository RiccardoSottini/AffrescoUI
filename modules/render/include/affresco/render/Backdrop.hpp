#pragma once

/// @file
/// Backdrop: what a part does to what is drawn behind it in its window (Panel::setBackdrop()), as CSS's
/// `backdrop-filter`: blurs it and changes its saturation, under the part's own colour. A bounded value: clamped()
/// brings any value, a document's included, into its range.

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace affresco {

/// The limits every backdrop value is clamped to (Backdrop::clamped()), and how many a frame blurs.
namespace backdropLimits {
/// Parts whose backdrop a frame blurs, in drawing order; the rest draw their colour alone.
inline constexpr std::size_t maxBlurredPerFrame = 8U;
inline constexpr float maxBlur = 48.0f;       ///< The largest blur, in window units.
inline constexpr float maxSaturation = 2.0f;  ///< The largest saturation of what is behind (1 keeps it).
} // namespace backdropLimits

namespace detail {

/// A value brought into a range, a non-finite one (NaN, an infinity) to a default instead.
/// @param value The value.
/// @param low The range's lower end.
/// @param high The range's upper end, at least low.
/// @param fallback What a non-finite value becomes.
/// @return It, in [low, high].
[[nodiscard]] inline float clampedOrDefault(float value, float low, float high, float fallback) noexcept {
	return std::isfinite(value) ? std::clamp(value, low, high) : fallback;
}

} // namespace detail

/// What a part does to what is drawn behind it: blurred by blur, at saturation, then covered by the part's own
/// colour as its alpha says (a translucent colour lets it show). Values outside their range are clamped where they
/// are applied (clamped()), so a renderer never sees one.
struct Backdrop {
	float blur = 0.0f;       ///< How much what is behind blurs, 0 to 48 window units.
	float saturation = 1.0f; ///< The saturation of what is behind, 0 (grey) to 2; 1 keeps it.

	/// It with every value in its range of backdropLimits; a non-finite value becomes the member's default.
	/// @return The clamped backdrop.
	[[nodiscard]] Backdrop clamped() const noexcept {
		const Backdrop defaults{};
		return {detail::clampedOrDefault(blur, 0.0f, backdropLimits::maxBlur, defaults.blur),
		        detail::clampedOrDefault(saturation, 0.0f, backdropLimits::maxSaturation, defaults.saturation)};
	}

	/// Whether it changes nothing behind: no blur, and the saturation kept.
	[[nodiscard]] bool isIdentity() const noexcept { return blur <= 0.0f && saturation == 1.0f; }

	/// Equal when every member is equal.
	friend bool operator==(const Backdrop&, const Backdrop&) = default;
};

} // namespace affresco
