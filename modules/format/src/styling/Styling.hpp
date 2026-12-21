#pragma once

/// @file
/// format::resolveBackdrop(), elevationShadow(), momentumOf() and contrastRatio(): a node's "backdrop" and
/// "elevation", and the "momentum" and "spring" of its "drag", read into the plain, bounded values the renderer draws
/// and moves (Backdrop, Shadow, Momentum).

#include "affresco/core/Json.hpp"
#include "affresco/render/Backdrop.hpp"
#include "affresco/render/Color.hpp"
#include "affresco/render/Momentum.hpp"
#include "affresco/render/Painter.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace affresco::format {

/// The highest elevation; a higher one is drawn at it.
inline constexpr float maxElevation = 24.0f;
/// The least contrast between text and a translucent part's colour, over a black and over a white backdrop.
inline constexpr float leastBackdropContrast = 4.5f;

/// A spring a drag's momentum may name, by its name.
struct NamedSpring {
	std::string_view name; ///< "gentle".
	DragSpring spring{};   ///< Its spring.
};

/// Every spring a drag may name, the default first.
/// @return smooth, gentle, snappy and bouncy.
[[nodiscard]] std::span<const NamedSpring> namedSprings() noexcept;

/// A spring by its name.
/// @param name "smooth", "gentle", "snappy" or "bouncy".
/// @return Its spring, or std::nullopt for another name.
[[nodiscard]] std::optional<DragSpring> springNamed(std::string_view name) noexcept;

/// The first problem of a "backdrop" value: `{"blur": 0 to 48, "saturation": 0 to 2}` or null.
/// @param value The value, as written; a value that is an expression ("{{...}}") is left to the runtime.
/// @param ranges Whether a number out of its range is a problem: true for a value as written, false for one a binding
/// gave, which is clamped instead.
/// @return {the place after the backdrop's own (".blur", or "" for the backdrop), what is wrong}, or std::nullopt
/// if it is well formed.
[[nodiscard]] std::optional<std::pair<std::string, std::string>> backdropProblem(const json& value,
                                                                                 bool ranges = true);

/// The first problem of a drag's "momentum" and "spring".
/// @param drag The "drag" value, as written.
/// @return {the place after the drag's own (".spring"), what is wrong}, or std::nullopt if they are well formed or
/// absent.
[[nodiscard]] std::optional<std::pair<std::string, std::string>> momentumProblem(const json& drag);

/// Reads a node's "backdrop", every value clamped to its range.
/// @param value The value, evaluated: `{"blur": n, "saturation": n}` or null.
/// @param at Its place, for errors.
/// @return The backdrop, or std::nullopt for null or one that changes nothing.
/// @throws DocumentError If it is malformed (backdropProblem(), its numbers' ranges aside: those are clamped).
[[nodiscard]] std::optional<Backdrop> resolveBackdrop(const json& value, const std::string& at);

/// Reads the momentum of a node's "drag".
/// @param drag The "drag" value: `{"data": ..., "momentum": true, "spring": name}`, or null.
/// @param at Its place, for errors.
/// @return The momentum, or std::nullopt when the drag has none.
/// @throws DocumentError If "momentum" isn't true or false, or "spring" names no spring or comes without momentum.
[[nodiscard]] std::optional<Momentum> momentumOf(const json& drag, const std::string& at);

/// The shadow of an elevation: straight down by half of it, as soft as one and a half times it.
/// @param elevation How high the part stands, 0 to maxElevation (clamped; non-finite is 0).
/// @return The shadow; none (transparent) for an elevation of 0.
[[nodiscard]] Shadow elevationShadow(float elevation) noexcept;

/// The contrast of text on a part's colour laid over a backdrop, as WCAG measures it.
/// @param text The text's colour (laid over the coloured backdrop by its alpha).
/// @param fill The part's colour (laid over the backdrop by its alpha).
/// @param backdrop What is behind, opaque.
/// @return The ratio, 1 to 21.
[[nodiscard]] float contrastRatio(Color text, Color fill, Color backdrop);

} // namespace affresco::format
