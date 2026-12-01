#pragma once

/// @file
/// @brief The blend modes' formulas, one function per mode, inline: the one place blendColors() and blendPixels()
/// and the compositor's rows take them from, so a row blended in one mode and the per-pixel call can't drift apart.
/// Private to the imaging module.

#include "affresco/imaging/Blend.hpp"

#include "Luminosity.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <type_traits>
#include <utility>

namespace affresco::imaging::detail {

/// @brief The separable blend function of a mode, for one channel.
/// @tparam mode A separable mode (normal to difference).
/// @param backdrop The channel below.
/// @param source The layer's channel.
/// @return The blended channel.
template <BlendMode mode> [[nodiscard]] inline float separable(float backdrop, float source) noexcept {
	if constexpr(mode == BlendMode::multiply) return backdrop * source;
	else if constexpr(mode == BlendMode::screen) return backdrop + source - backdrop * source;
	else if constexpr(mode == BlendMode::overlay)
		return backdrop <= 0.5f ? 2.0f * backdrop * source : 1.0f - 2.0f * (1.0f - backdrop) * (1.0f - source);
	else if constexpr(mode == BlendMode::softLight) {
		if(source <= 0.5f) return backdrop - (1.0f - 2.0f * source) * backdrop * (1.0f - backdrop);
		const float curve =
		    backdrop <= 0.25f ? ((16.0f * backdrop - 12.0f) * backdrop + 4.0f) * backdrop : std::sqrt(backdrop);
		return backdrop + (2.0f * source - 1.0f) * (curve - backdrop);
	} else if constexpr(mode == BlendMode::darken) return std::min(backdrop, source);
	else if constexpr(mode == BlendMode::lighten) return std::max(backdrop, source);
	else if constexpr(mode == BlendMode::difference) return std::abs(backdrop - source);
	else return source;
}

/// @brief Brings a colour into 0 to 1 keeping its luminosity.
/// @param color The colour.
/// @return It, brought in.
[[nodiscard]] inline Pixel clipColor(Pixel color) noexcept {
	const float lum = luminosityOf(color);
	const float low = std::min({color.red, color.green, color.blue});
	const float high = std::max({color.red, color.green, color.blue});
	const auto scale = [&](float factor, float limit) {
		for(float* channel : {&color.red, &color.green, &color.blue})
			*channel = lum + (*channel - lum) * factor / std::max(limit, 1e-6f);
	};
	if(low < 0.0f) scale(lum, lum - low);
	if(high > 1.0f) scale(1.0f - lum, high - lum);
	return color;
}

/// @brief A colour with another luminosity.
/// @param color The colour.
/// @param lum The luminosity.
/// @return It.
[[nodiscard]] inline Pixel setLuminosity(const Pixel& color, float lum) noexcept {
	const float shift = lum - luminosityOf(color);
	return clipColor({color.red + shift, color.green + shift, color.blue + shift, color.alpha});
}

/// @brief The saturation of a colour: its highest channel less its lowest.
/// @param color The colour.
/// @return It.
[[nodiscard]] inline float saturationOf(const Pixel& color) noexcept {
	return std::max({color.red, color.green, color.blue}) - std::min({color.red, color.green, color.blue});
}

/// @brief A colour with another saturation, keeping the order of its channels.
/// @param color The colour.
/// @param saturation The saturation.
/// @return It.
[[nodiscard]] inline Pixel setSaturation(Pixel color, float saturation) noexcept {
	std::array<float*, 3> order{&color.red, &color.green, &color.blue};
	std::ranges::sort(order, [](const float* left, const float* right) { return *left < *right; });
	float& low = *order[0];
	float& middle = *order[1];
	float& high = *order[2];
	if(high > low) {
		middle = (middle - low) * saturation / (high - low);
		high = saturation;
	} else middle = high = 0.0f;
	low = 0.0f;
	return color;
}

/// @brief blendColors() in one mode.
/// @tparam mode The mode.
/// @param backdrop The colour below.
/// @param source The layer's colour.
/// @return The blended colour.
template <BlendMode mode>
[[nodiscard]] inline Pixel blendColorsIn(const Pixel& backdrop, const Pixel& source) noexcept {
	if constexpr(mode == BlendMode::hue)
		return setLuminosity(setSaturation(source, saturationOf(backdrop)), luminosityOf(backdrop));
	else if constexpr(mode == BlendMode::saturation)
		return setLuminosity(setSaturation(backdrop, saturationOf(source)), luminosityOf(backdrop));
	else if constexpr(mode == BlendMode::color) return setLuminosity(source, luminosityOf(backdrop));
	else if constexpr(mode == BlendMode::luminosity) return setLuminosity(backdrop, luminosityOf(source));
	else
		return {separable<mode>(backdrop.red, source.red), separable<mode>(backdrop.green, source.green),
		        separable<mode>(backdrop.blue, source.blue), 1.0f};
}

/// @brief blendPixels() in one mode.
/// @tparam mode The mode.
/// @param backdrop The pixel below.
/// @param source The layer's pixel.
/// @param opacity The layer's opacity.
/// @return The pixel blended.
template <BlendMode mode>
[[nodiscard]] inline Pixel blendPixelsIn(const Pixel& backdrop, const Pixel& source, float opacity) noexcept {
	const float sourceAlpha = clamped(source.alpha * opacity);
	const float backdropAlpha = clamped(backdrop.alpha);
	const float alpha = sourceAlpha + backdropAlpha * (1.0f - sourceAlpha);
	if(alpha <= 0.0f) return {};
	const Pixel mixed = [&] {
		if constexpr(mode != BlendMode::normal) return blendColorsIn<mode>(backdrop, source);
		else return source;
	}();
	const auto channel = [&](float below, float above, float blended) {
		const float colour = (1.0f - backdropAlpha) * above + backdropAlpha * blended;
		return (sourceAlpha * colour + (1.0f - sourceAlpha) * backdropAlpha * below) / alpha;
	};
	return {channel(backdrop.red, source.red, mixed.red), channel(backdrop.green, source.green, mixed.green),
	        channel(backdrop.blue, source.blue, mixed.blue), alpha};
}

/// @brief Calls a function with a blend mode as a compile-time constant, so a loop over pixels can leave the mode's
/// choice outside it. A value past the modes is taken as normal, as the formulas take it.
/// @tparam from The first mode compared (the recursion's).
/// @param mode The mode.
/// @param function Called as function(std::integral_constant<BlendMode, mode>{}).
/// @return What it returns.
template <BlendMode from = BlendMode::normal, typename Function>
decltype(auto) withBlendMode(BlendMode mode, Function&& function) {
	constexpr auto index = static_cast<std::size_t>(from);
	if constexpr(index + 1 < blendModeCount) {
		if(index == 0 && static_cast<std::size_t>(mode) >= blendModeCount) mode = BlendMode::normal;
		if(mode != from)
			return withBlendMode<static_cast<BlendMode>(index + 1)>(mode, std::forward<Function>(function));
	}
	return function(std::integral_constant<BlendMode, from>{});
}

} // namespace affresco::imaging::detail
