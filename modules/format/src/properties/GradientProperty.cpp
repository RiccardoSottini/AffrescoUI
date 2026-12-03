/// @file
/// @brief The "gradient" property of every panel (format::Properties::gradient()): its background as a linear or
/// radial gradient of colour stops, over its "color", as CSS's linear-gradient() and radial-gradient().

#include "Properties.hpp"
#include "PropertyValues.hpp"

#include <format>

namespace affresco::format {

namespace {

/// @brief The angle when a gradient gives none: top to bottom, as in CSS.
constexpr double defaultAngle = 180.0;

/// @brief Reads a stop's position.
/// @param value A number from 0 (the start) to 1 (the end).
/// @param at Its place, for errors.
/// @return The position.
double stopPosition(const json& value, const std::string& at) {
	const float position = finiteNumber(value, at);
	if(position < 0.0f || position > 1.0f) fail(at, "expected a position from 0 (the start) to 1 (the end)");
	return position;
}

/// @brief Reads a gradient written as an object, but its stops: its kind and its angle.
/// @param value The object, `{"kind", "angle", "stops"}`.
/// @param at Its place, for errors.
/// @param result Receives the kind and the angle.
/// @return Its stops.
/// @throws DocumentError If a key is unknown, a value isn't one, or the stops are missing.
const json& gradientHead(const json& value, const std::string& at, Gradient& result) {
	for(const auto& [key, item] : value.items()) {
		const std::string place = std::format("{}.{}", at, key);
		if(key == "kind") {
			const std::string kind = string(item, place);
			if(kind != "linear" && kind != "radial") fail(place, R"(expected "linear" or "radial")");
			result.kind = kind == "radial" ? Gradient::Kind::Radial : Gradient::Kind::Linear;
		} else if(key == "angle") result.angle = finiteNumber(item, place);
		else if(key != "stops") fail(place, "unknown property (expected kind, angle or stops)");
	}
	if(!value.contains("stops")) fail(at, R"(expected "stops": the gradient's colours)");
	return value["stops"];
}

/// @brief Reads one stop: a colour at its even place, or `{"at", "color"}`.
/// @param stop The stop.
/// @param place Its place, for errors.
/// @param evenAt Where it is when it says nothing (spread evenly).
/// @param colorOf Reads a colour, given it and its place.
/// @return The stop.
/// @throws DocumentError If it isn't one.
template <typename ColorOf>
GradientStop readStop(const json& stop, const std::string& place, double evenAt, const ColorOf& colorOf) {
	GradientStop read{.at = evenAt, .color = {}};
	if(!stop.is_object()) {
		read.color = colorOf(stop, place);
		return read;
	}
	for(const auto& [key, item] : stop.items())
		if(key != "at" && key != "color")
			fail(std::format("{}.{}", place, key), "unknown property (expected at or color)");
	if(stop.contains("at")) read.at = stopPosition(stop["at"], place + ".at");
	if(!stop.contains("color")) fail(place, R"(expected "color")");
	read.color = colorOf(stop["color"], place + ".color");
	return read;
}

} // namespace

// A list of colours spread evenly from top to bottom, or {"kind", "angle", "stops"}, each stop a colour (spread
// evenly) or {"at", "color"}
std::shared_ptr<const Gradient> Properties::gradient(const json& value, const std::string& at) const {
	Gradient result{.angle = defaultAngle};
	if(!value.is_array() && !value.is_object()) fail(at, "expected a list of colours or {kind, angle, stops}");
	const json& stops = value.is_object() ? gradientHead(value, at, result) : value;
	const std::string stopsAt = value.is_object() ? at + ".stops" : at;
	if(!stops.is_array() || stops.empty()) fail(stopsAt, "expected a list of colours or {at, color} stops");
	if(stops.size() > maxGradientStops) fail(stopsAt, std::format("at most {} stops", maxGradientStops));

	const auto colorOf = [this](const json& given, const std::string& place) { return color(given, place); };
	const double last = static_cast<double>(stops.size() - 1);
	for(std::size_t index = 0; index < stops.size(); ++index)
		result.stops.push_back(readStop(stops[index], std::format("{}[{}]", stopsAt, index),
		                                last > 0.0 ? static_cast<double>(index) / last : 0.0, colorOf));
	normalizeGradient(result);
	return std::make_shared<const Gradient>(std::move(result));
}

} // namespace affresco::format
