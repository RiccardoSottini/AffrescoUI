#pragma once

/// @file
/// html::css: numbers, colours and what is made of them as CSS and SVG write them. Nothing here takes a text from an
/// app.

#include "affresco/render/Geometry.hpp"
#include "affresco/render/Gradient.hpp"
#include "affresco/render/Painter.hpp"
#include "affresco/render/Transform.hpp"

#include <string>
#include <string_view>

namespace affresco::html::css {

/// How much thicker, and how much further apart, the characters of a bold text are: as the window draws them
/// (FontStyle::bold), a 24th of the font's size.
inline constexpr std::string_view boldShare = "0.0417em";

/// A number: up to 3 decimals, no exponent.
/// @param value The number; one that isn't finite, or is past a million million, is 0.
/// @return It.
[[nodiscard]] std::string number(double value);
/// A length in pixels ("12.5px").
/// @param value The length.
/// @return It.
[[nodiscard]] std::string px(float value);
/// A colour ("#rrggbb" or "#rrggbbaa").
/// @param color The colour.
/// @return It.
[[nodiscard]] std::string color(Color color);
/// The radii of a box's corners.
/// @param radii The radii.
/// @return They, or one when they are the same.
[[nodiscard]] std::string radius(const CornerRadii& radii);
/// A border inside a box's edge as a shadow, which takes no room.
/// @param width The border's width.
/// @param color Its colour.
/// @return It.
[[nodiscard]] std::string innerBorder(float width, Color color);
/// A box's shadow.
/// @param shadow The shadow.
/// @return It.
[[nodiscard]] std::string shadow(const Shadow& shadow);
/// A gradient, as an image.
/// @param gradient The gradient.
/// @return It.
[[nodiscard]] std::string gradient(const Gradient& gradient);
/// A transform about a box's corner, for `transform-origin: 0 0`.
/// @param transform The transform, in the space @p origin is in.
/// @param origin The box's corner.
/// @return matrix(...).
[[nodiscard]] std::string matrix(const Affine2& transform, Vec2 origin);

} // namespace affresco::html::css
