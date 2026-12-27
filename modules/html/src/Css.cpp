/// @file
/// html::css: values as CSS and SVG write them.

#include "Css.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <system_error>

namespace affresco::html::css {

std::string number(double value) {
	constexpr double largest = 1.0e12;
	const double rounded =
	    std::isfinite(value) && std::abs(value) < largest ? std::round(value * 1000.0) / 1000.0 : 0.0;
	std::array<char, 40> text{};
	const auto written =
	    std::to_chars(text.data(), text.data() + text.size(), rounded == 0.0 ? 0.0 : rounded, std::chars_format::fixed);
	return written.ec == std::errc() ? std::string(text.data(), written.ptr) : std::string("0");
}

std::string px(float value) { return number(value) + "px"; }

std::string color(Color color) { return color.toHex(); }

std::string radius(const CornerRadii& radii) {
	if(radii.topLeft == radii.topRight && radii.topLeft == radii.bottomRight && radii.topLeft == radii.bottomLeft)
		return px(radii.topLeft);
	return px(radii.topLeft) + " " + px(radii.topRight) + " " + px(radii.bottomRight) + " " + px(radii.bottomLeft);
}

std::string innerBorder(float width, Color color) { return "inset 0 0 0 " + px(width) + " " + css::color(color); }

std::string shadow(const Shadow& shadow) {
	return px(shadow.offset.x) + " " + px(shadow.offset.y) + " " + px(shadow.blur) + " " + css::color(shadow.color);
}

std::string gradient(const Gradient& gradient) {
	std::string out = gradient.kind == Gradient::Kind::Radial ? "radial-gradient(farthest-corner"
	                                                          : "linear-gradient(" + number(gradient.angle) + "deg";
	for(const GradientStop& stop : gradient.stops)
		out += ", " + css::color(stop.color) + " " + number(stop.at * 100.0) + "%";
	return out + ")";
}

std::string matrix(const Affine2& transform, Vec2 origin) {
	const Vec2 moved = transform.apply(origin);
	return "matrix(" + number(transform.a) + ", " + number(transform.b) + ", " + number(transform.c) + ", " +
	       number(transform.d) + ", " + number(moved.x - origin.x) + ", " + number(moved.y - origin.y) + ")";
}

} // namespace affresco::html::css
