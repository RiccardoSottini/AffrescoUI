#pragma once

/// @file
/// Materials, weight and light: what a part is made of (MaterialLook, Panel::setMaterial()), how heavy it feels
/// (Weight, Panel::setWeight()) and the one light of a window that lights every material (Light, Window::setLight()).
/// Each is a bounded value: clamped() brings any value, a document's included, into its range.

#include "affresco/render/Color.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace affresco {

/// The kinds of material the engine draws (MaterialLook::kind).
enum class MaterialKind : std::uint8_t {
	None,  ///< No material: the panel's own colour, as without one.
	Glass, ///< Frosted glass: it blurs what is drawn behind it in the window, tints it and lights its rim.
	Paper, ///< Paper: the tint with a fine fibre grain, lit softly across its face.
	Metal, ///< Metal: a band of light across the face, fine brushing and a bright rim on the lit edges.
	Matte  ///< Matte: the tint and a faint rim only.
};

/// The limits every material value is clamped to (MaterialLook::clamped(), Weight::clamped(), Light::clamped()).
namespace materialLimits {
/// Glass parts blurred per frame, in drawing order; the rest draw their tint.
inline constexpr std::size_t maxBlurredGlassPerFrame = 8U;
inline constexpr float maxGlassBlur = 48.0f;   ///< The largest blur, in window units.
inline constexpr float maxSaturation = 2.0f;   ///< The largest saturation of what glass shows (1 keeps it).
inline constexpr float maxRefraction = 1.0f;   ///< The most glass's rim bends what is behind it.
inline constexpr float maxRim = 1.0f;          ///< The brightest edge light.
inline constexpr float maxGrain = 0.25f;       ///< The strongest grain (paper's fibre, metal's brushing).
inline constexpr float maxElevation = 32.0f;   ///< The highest a part stands, in window units (its shadow).
inline constexpr float minMass = 0.25f;        ///< The lightest weight.
inline constexpr float maxMass = 8.0f;         ///< The heaviest weight.
inline constexpr float maxBounce = 0.9f;       ///< The most a part bounces (0: none).
inline constexpr float maxFriction = 1.0f;     ///< The most a flicked part is slowed (0: least).
inline constexpr float minLightHeight = 10.0f; ///< The lowest light, in degrees above the screen.
inline constexpr float maxLightHeight = 90.0f; ///< The highest light: straight above the screen.
inline constexpr float maxWarmth = 1.0f;       ///< The warmest light; its negative is the coolest.
} // namespace materialLimits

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

/// How a material looks: its kind and its values. Values outside their range are clamped where they are applied
/// (clamped()), so a renderer never sees one; the format fills those left out from the kind's defaults.
struct MaterialLook {
	MaterialKind kind = MaterialKind::None; ///< What it is made of.
	Color tint{1.0f, 1.0f, 1.0f, 0.7f};     ///< Its colour; glass shows what is behind through it.
	float blur = 0.0f;                      ///< Glass: how much what is behind blurs, 0 to 48 units.
	float saturation = 1.0f;                ///< Glass: the saturation of what is behind, 0 (grey) to 2; 1 keeps it.
	float refraction = 0.0f;                ///< Glass: how much the rim bends what is behind, 0 to 1.
	float rim = 0.0f;                       ///< The edge light, brightest where the edge faces the light, 0 to 1.
	float grain = 0.0f;                     ///< Paper's fibre and metal's brushing, 0 to 0.25.
	float elevation = 0.0f;                 ///< How high it stands, 0 to 32 units: the light casts its shadow.

	/// It with every value in its range: each channel of the tint in [0, 1], and every number in its range of
	/// materialLimits. A non-finite value becomes the member's default (a channel of the tint, 0); an unknown kind
	/// becomes None.
	/// @return The clamped look.
	[[nodiscard]] MaterialLook clamped() const noexcept {
		const MaterialLook defaults{};
		const auto channel = [](float value) { return detail::clampedOrDefault(value, 0.0f, 1.0f, 0.0f); };
		MaterialLook result = *this;
		if(std::to_underlying(kind) > std::to_underlying(MaterialKind::Matte)) result.kind = MaterialKind::None;
		result.tint = {channel(tint.r), channel(tint.g), channel(tint.b), channel(tint.a)};
		result.blur = detail::clampedOrDefault(blur, 0.0f, materialLimits::maxGlassBlur, defaults.blur);
		result.saturation =
		    detail::clampedOrDefault(saturation, 0.0f, materialLimits::maxSaturation, defaults.saturation);
		result.refraction =
		    detail::clampedOrDefault(refraction, 0.0f, materialLimits::maxRefraction, defaults.refraction);
		result.rim = detail::clampedOrDefault(rim, 0.0f, materialLimits::maxRim, defaults.rim);
		result.grain = detail::clampedOrDefault(grain, 0.0f, materialLimits::maxGrain, defaults.grain);
		result.elevation = detail::clampedOrDefault(elevation, 0.0f, materialLimits::maxElevation, defaults.elevation);
		return result;
	}

	/// Equal when every member is equal.
	friend bool operator==(const MaterialLook&, const MaterialLook&) = default;
};

/// How heavy a part feels: its moves follow a spring and a drag carries it (Panel::setWeight()).
struct Weight {
	float mass = 1.0f;     ///< 0.25 to 8: heavier parts move slower and trail the pointer further.
	float bounce = 0.15f;  ///< 0 to 0.9: how far it overshoots before it settles (the spring's damping is 1 − bounce).
	float friction = 0.5f; ///< 0 to 1: how quickly a flicked part slows, so how far it travels.

	/// It with every value in its range of materialLimits; a non-finite value becomes the member's default.
	/// @return The clamped weight.
	[[nodiscard]] Weight clamped() const noexcept {
		const Weight defaults{};
		return {detail::clampedOrDefault(mass, materialLimits::minMass, materialLimits::maxMass, defaults.mass),
		        detail::clampedOrDefault(bounce, 0.0f, materialLimits::maxBounce, defaults.bounce),
		        detail::clampedOrDefault(friction, 0.0f, materialLimits::maxFriction, defaults.friction)};
	}

	/// Equal when every member is equal.
	friend bool operator==(const Weight&, const Weight&) = default;
};

/// A window's one light: where it comes from, how high it stands and its colour (the kit tokens `kit.lightAngle`,
/// `kit.lightHeight` and `kit.lightWarmth`). It lights every material's rim and casts the shadow of its elevation.
struct Light {
	float angle = 315.0f; ///< Where it comes from, in degrees clockwise from the top of the screen: 315 is top left.
	float height = 55.0f; ///< How high it stands, 10 to 90 degrees above the screen.
	float warmth = 0.0f;  ///< Its colour, −1 (cool) to 1 (warm); 0 is white.

	/// It with every value in its range: the angle in [0, 360), the height and warmth in their ranges of
	/// materialLimits; a non-finite value becomes the member's default.
	/// @return The clamped light.
	[[nodiscard]] Light clamped() const noexcept {
		const Light defaults{};
		float turned = std::isfinite(angle) ? std::fmod(angle, 360.0f) : defaults.angle;
		if(turned < 0.0f) turned += 360.0f;
		if(turned >= 360.0f) turned = 0.0f; // a tiny negative angle rounds up to 360
		return {
		    turned,
		    detail::clampedOrDefault(height, materialLimits::minLightHeight, materialLimits::maxLightHeight,
			                         defaults.height),
		    detail::clampedOrDefault(warmth, -materialLimits::maxWarmth, materialLimits::maxWarmth, defaults.warmth)};
	}

	/// Equal when every member is equal.
	friend bool operator==(const Light&, const Light&) = default;
};

} // namespace affresco
