/// @file
/// The work of the expression functions of the creative controls' values: curve and gradientColor.

#include "InterfaceWork.hpp"

#include "CreativeValues.hpp"

#include <array>
#include <vector>

namespace affresco::format::detail {
namespace {

/// A curve's value at an input: curve(points, x, interpolation?).
/// @param call The points (a list of [x, y], or a curves value with "points"), the input and the interpolation
/// ("monotone", the default, "linear" or "bezier").
/// @return The output, 0 to 1.
Value curve(const Call& call) {
	if(!call[0].isList() && !call[0].isObject()) call.fail("expected a list of points or a curves value");
	const json given = call[0].toJson();
	std::vector<CurvePoint> points = curvePointsFromJson(given.is_object() ? given.value("points", json()) : given);
	normalizeCurve(points);
	CurveInterpolation interpolation = CurveInterpolation::Monotone;
	if(call.size() > 2) {
		if(!call[2].isText()) call.fail(R"(expected "monotone", "linear" or "bezier")");
		const auto named = curveInterpolationFromName(call[2].text());
		if(!named) call.fail(R"(expected "monotone", "linear" or "bezier")");
		interpolation = *named;
	}
	return Value::fromNumber(evaluateCurve(points, interpolation, call.number(1)));
}

/// A gradient's colour at a position: gradientColor(gradient, at).
/// @param call The gradient (a gradient value) and the position, 0 to 1.
/// @return The colour, "#rrggbbaa".
Value gradientColor(const Call& call) {
	if(!call[0].isObject()) call.fail("expected a gradient: { kind, angle, stops }");
	const Gradient gradient = gradientFromJson(call[0].toJson());
	return Value::fromText(colorToJson(sampleGradient(gradient.stops, call.number(1))));
}

/// The functions this file works out.
constexpr auto table = std::to_array<FunctionWork>({
    {.name = "curve", .apply = curve},
    {.name = "gradientColor", .apply = gradientColor},
});

} // namespace

std::span<const FunctionWork> curveWork() noexcept { return table; }

} // namespace affresco::format::detail
