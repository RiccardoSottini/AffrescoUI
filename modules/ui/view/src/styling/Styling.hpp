#pragma once

/// @file
/// format::resolveBackdrop(), elevationShadow(), momentumOf() and contrastRatio(): a node's "backdrop" and
/// "elevation", and the "momentum" and "spring" of its "drag", read into the plain, bounded values the renderer draws
/// and moves (Backdrop, Shadow, Momentum).

#include "StylingRules.hpp"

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

} // namespace affresco::format
