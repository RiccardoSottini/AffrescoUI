/// @file
/// @brief Vector content as JSON: a type or shape layer's content and a path's anchors, written and read back checked
/// and bounded.

#include "affresco/imaging/Shapes.hpp"

#include "affresco/render/RichText.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>

namespace affresco::imaging {

namespace {

/// @brief The names of the content kinds, in ContentKind's order.
constexpr std::array<std::string_view, 3> contentNames{"none", "text", "shape"};
/// @brief The names of the shape kinds, in ShapeKind's order.
constexpr std::array<std::string_view, 5> shapeNames{"rectangle", "ellipse", "polygon", "line", "path"};
/// @brief The names of the alignments, in TextAlign's order.
constexpr std::array<std::string_view, 3> alignNames{"left", "center", "right"};

/// @brief A colour as "#rrggbbaa".
/// @param pixel The colour.
[[nodiscard]] std::string hexOfPixel(const Pixel& pixel) {
	const Pixel colour = clamped(pixel);
	std::array<char, 10> text{};
	std::snprintf(text.data(), text.size(), "#%02x%02x%02x%02x", static_cast<unsigned>(byteFromUnit(colour.red)),
	              static_cast<unsigned>(byteFromUnit(colour.green)), static_cast<unsigned>(byteFromUnit(colour.blue)),
	              static_cast<unsigned>(byteFromUnit(colour.alpha)));
	return text.data();
}

/// @brief A colour from "#rrggbb" or "#rrggbbaa".
/// @param value The text.
/// @return It, or std::nullopt.
[[nodiscard]] std::optional<Pixel> pixelOfHex(const json& value) {
	if(!value.is_string()) return std::nullopt;
	std::string text = value.get<std::string>();
	if(text.starts_with('#')) text.erase(0, 1);
	if(text.size() != 6 && text.size() != 8) return std::nullopt;
	std::array<float, 4> channels{0.0f, 0.0f, 0.0f, 1.0f};
	for(std::size_t index = 0; index * 2 < text.size(); ++index) {
		unsigned byte = 0;
		const char* begin = text.data() + index * 2;
		const auto [end, error] = std::from_chars(begin, begin + 2, byte, 16);
		if(error != std::errc{} || end != begin + 2) return std::nullopt;
		channels[index] = unitFromByte(static_cast<std::uint8_t>(byte));
	}
	return Pixel{channels[0], channels[1], channels[2], channels[3]};
}

/// @brief A finite number of an object, clamped to a range, or the fallback.
/// @param value The object.
/// @param key The key.
/// @param low The least.
/// @param high The most.
/// @param fallback When absent.
/// @throws DocumentError If it is present but not a finite number.
[[nodiscard]] float numberIn(const json& value, const char* key, float low, float high, float fallback) {
	const auto found = value.find(key);
	if(found == value.end()) return fallback;
	if(!found->is_number() || !std::isfinite(found->get<double>()))
		throw DocumentError(std::string(key) + " is a number");
	return static_cast<float>(std::clamp(found->get<double>(), static_cast<double>(low), static_cast<double>(high)));
}

/// @brief The index of a name among names, or a DocumentError.
/// @param names The names.
/// @param value The name.
/// @param what What it names, for the error.
[[nodiscard]] std::size_t indexIn(std::span<const std::string_view> names, const json& value, const char* what) {
	if(value.is_string())
		for(std::size_t index = 0; index < names.size(); ++index)
			if(names[index] == value.get<std::string>()) return index;
	throw DocumentError(std::string("unknown ") + what);
}

/// @brief The farthest a coordinate of vector content goes from the image.
constexpr float farthest = 1e6f;

} // namespace

std::span<const std::string_view> contentKindNames() noexcept { return contentNames; }

std::span<const std::string_view> shapeKindNames() noexcept { return shapeNames; }

std::span<const std::string_view> textAlignNames() noexcept { return alignNames; }

json pointsToJson(std::span<const PathPoint> points) {
	json out = json::array();
	for(const PathPoint& point : points)
		out.push_back({{"x", point.anchor.x},
		               {"y", point.anchor.y},
		               {"inX", point.in.x},
		               {"inY", point.in.y},
		               {"outX", point.out.x},
		               {"outY", point.out.y}});
	return out;
}

std::vector<PathPoint> pointsFromJson(const json& value) {
	if(!value.is_array()) throw DocumentError("points is an array");
	if(value.size() > maxPathPoints) throw DocumentError("at most " + std::to_string(maxPathPoints) + " points");
	std::vector<PathPoint> points;
	points.reserve(value.size());
	for(const json& item : value) {
		if(!item.is_object()) throw DocumentError("a point is an object");
		PathPoint point;
		point.anchor = {numberIn(item, "x", -farthest, farthest, 0.0f), numberIn(item, "y", -farthest, farthest, 0.0f)};
		point.in = {numberIn(item, "inX", -farthest, farthest, point.anchor.x),
		            numberIn(item, "inY", -farthest, farthest, point.anchor.y)};
		point.out = {numberIn(item, "outX", -farthest, farthest, point.anchor.x),
		             numberIn(item, "outY", -farthest, farthest, point.anchor.y)};
		points.push_back(point);
	}
	return points;
}

json contentToJson(const LayerContent& content) {
	json value{{"kind", contentNames.at(static_cast<std::size_t>(content.kind))},
	           {"x", content.origin.x},
	           {"y", content.origin.y},
	           {"fill", hexOfPixel(content.fill)}};
	if(content.kind != ContentKind::shape) { // none: both, as a tool's settings for new type and shapes
		value.update({{"text", content.text},
		              {"font", content.font},
		              {"size", content.size},
		              {"leading", content.leading},
		              {"bold", content.bold},
		              {"italic", content.italic},
		              {"align", alignNames.at(static_cast<std::size_t>(content.align))},
		              {"tracking", content.tracking}});
		if(!content.kerning.empty()) value["kerning"] = content.kerning;
	}
	if(content.kind != ContentKind::text) {
		value.update({{"shape", shapeNames.at(static_cast<std::size_t>(content.shape))},
		              {"x2", content.corner.x},
		              {"y2", content.corner.y},
		              {"radius", content.radius},
		              {"sides", content.sides},
		              {"stroke", hexOfPixel(content.stroke)},
		              {"strokeWidth", content.strokeWidth},
		              {"closed", content.closed}});
		if(content.shape == ShapeKind::path && content.kind == ContentKind::shape)
			value["points"] = pointsToJson(content.points);
	}
	return value;
}

namespace {

/// @brief Reads the spacing of a layer's text (tracking, kerning), each kept when absent.
/// @param value The content's JSON object.
/// @param content The content to update.
/// @throws DocumentError If a field is invalid.
void readSpacingFields(const json& value, LayerContent& content) {
	content.tracking = numberIn(value, "tracking", -500.0f, 2000.0f, content.tracking);
	const auto kerning = value.find("kerning");
	if(kerning == value.end()) return;
	if(!kerning->is_object() || kerning->size() > maxKerningPairs)
		throw DocumentError("kerning maps pairs of characters to amounts, at most " + std::to_string(maxKerningPairs));
	content.kerning.clear();
	for(const auto& [pair, amount] : kerning->items()) {
		if(pair.size() > 8 || codepointsOf(pair).size() != 2 || !amount.is_number())
			throw DocumentError("kerning's keys are two characters and its values numbers");
		const auto added = amount.get<float>();
		if(added != 0.0f) content.kerning[pair] = std::clamp(added, -500.0f, 2000.0f);
	}
}

/// @brief Reads the type fields of a layer's content (text, font, size, leading, bold, italic, align, tracking,
/// kerning), each kept when absent.
/// @param value The content's JSON object.
/// @param content The content to update.
/// @throws DocumentError If a field is invalid.
void readTextFields(const json& value, LayerContent& content) {
	if(const auto text = value.find("text"); text != value.end()) {
		if(!text->is_string() || text->get<std::string>().size() > maxTextBytes)
			throw DocumentError("text is at most " + std::to_string(maxTextBytes) + " bytes");
		content.text = text->get<std::string>();
	}
	if(const auto font = value.find("font"); font != value.end()) {
		if(!font->is_string() || font->get<std::string>().size() > 64) throw DocumentError("font is a short name");
		content.font = font->get<std::string>();
	}
	content.size = numberIn(value, "size", 1.0f, 1000.0f, content.size);
	content.leading = numberIn(value, "leading", 0.5f, 5.0f, content.leading);
	if(const auto bold = value.find("bold"); bold != value.end() && bold->is_boolean())
		content.bold = bold->get<bool>();
	if(const auto italic = value.find("italic"); italic != value.end() && italic->is_boolean())
		content.italic = italic->get<bool>();
	if(value.contains("align"))
		content.align = static_cast<TextAlign>(indexIn(alignNames, value["align"], "alignment"));
	readSpacingFields(value, content);
}

/// @brief Reads the shape fields of a layer's content (shape, radius, sides, strokeWidth, closed, points), each kept
/// when absent.
/// @param value The content's JSON object.
/// @param content The content to update.
/// @throws DocumentError If a field is invalid.
void readShapeFields(const json& value, LayerContent& content) {
	if(value.contains("shape")) content.shape = static_cast<ShapeKind>(indexIn(shapeNames, value["shape"], "shape"));
	content.radius = numberIn(value, "radius", 0.0f, farthest, content.radius);
	content.sides = static_cast<int>(numberIn(value, "sides", 3.0f, 64.0f, static_cast<float>(content.sides)));
	content.strokeWidth = numberIn(value, "strokeWidth", 0.0f, 1000.0f, content.strokeWidth);
	if(const auto closed = value.find("closed"); closed != value.end() && closed->is_boolean())
		content.closed = closed->get<bool>();
	if(value.contains("points")) content.points = pointsFromJson(value["points"]);
}

} // namespace

void readContent(const json& value, LayerContent& content) {
	if(!value.is_object()) throw DocumentError("a layer's content is an object");
	if(value.contains("kind"))
		content.kind = static_cast<ContentKind>(indexIn(contentNames, value["kind"], "content kind"));
	readTextFields(value, content);
	content.origin = {numberIn(value, "x", -farthest, farthest, content.origin.x),
	                  numberIn(value, "y", -farthest, farthest, content.origin.y)};
	content.corner = {numberIn(value, "x2", -farthest, farthest, content.corner.x),
	                  numberIn(value, "y2", -farthest, farthest, content.corner.y)};
	readShapeFields(value, content);
	for(const auto& [key, colour] : {std::pair{"fill", &content.fill}, std::pair{"stroke", &content.stroke}})
		if(const auto found = value.find(key); found != value.end()) {
			const auto parsed = pixelOfHex(*found);
			if(!parsed) throw DocumentError(std::string(key) + " is a colour \"#rrggbb\"");
			*colour = *parsed;
		}
}

} // namespace affresco::imaging
