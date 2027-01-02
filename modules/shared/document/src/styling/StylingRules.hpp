#pragma once

/// @file
/// What a node's "backdrop" and its drag's "momentum" and "spring" may hold, and contrastRatio(): the checks the
/// document's reader and the checker share. The values the renderer draws are Styling.hpp's.

#include "affresco/core/Color.hpp"
#include "affresco/core/Json.hpp"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace affresco::format {

/// The largest blur of a backdrop, in window units (backdropLimits::maxBlur).
inline constexpr float maxBackdropBlur = 48.0f;
/// The largest saturation of what is behind a part (backdropLimits::maxSaturation).
inline constexpr float maxBackdropSaturation = 2.0f;
/// The highest elevation; a higher one is drawn at it.
inline constexpr float maxElevation = 24.0f;
/// The least contrast between text and a translucent part's colour, over a black and over a white backdrop.
inline constexpr float leastBackdropContrast = 4.5f;
/// The springs a drag may name, the default first.
inline constexpr std::array<std::string_view, 4> springNames{"smooth", "gentle", "snappy", "bouncy"};

/// The first problem of a "backdrop" value: `{"blur": 0 to 48, "saturation": 0 to 2}` or null.
/// @param value The value, as written; a value that is an expression ("{{...}}") is left to the runtime.
/// @param ranges Whether a number out of its range is a problem: true for a value as written, false for one a binding
/// gave, which is clamped instead.
/// @return {the place after the backdrop's own (".blur", or "" for the backdrop), what is wrong}, or std::nullopt
/// if it is well formed.
[[nodiscard]] std::optional<std::pair<std::string, std::string>> backdropProblem(const json& value, bool ranges = true);

/// The first problem of a drag's "momentum" and "spring".
/// @param drag The "drag" value, as written.
/// @return {the place after the drag's own (".spring"), what is wrong}, or std::nullopt if they are well formed or
/// absent.
[[nodiscard]] std::optional<std::pair<std::string, std::string>> momentumProblem(const json& drag);

/// The contrast of text on a part's colour laid over a backdrop, as WCAG measures it.
/// @param text The text's colour (laid over the coloured backdrop by its alpha).
/// @param fill The part's colour (laid over the backdrop by its alpha).
/// @param backdrop What is behind, opaque.
/// @return The ratio, 1 to 21.
[[nodiscard]] float contrastRatio(Color text, Color fill, Color backdrop);

} // namespace affresco::format
