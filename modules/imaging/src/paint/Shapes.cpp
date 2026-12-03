/// @file
/// @brief Vector content drawn: paths flattened, strokes as unions of segments and round joins, and the pixels of type
/// and shape layers.

#include "affresco/imaging/Shapes.hpp"

#include "GlyphOutline.hpp"

#include "affresco/render/Font.hpp"
#include "affresco/render/RichText.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <cmath>
#include <numbers>
#include <string_view>

namespace affresco::imaging {

namespace {

/// @brief The points of a full turn of an ellipse's outline.
constexpr int ellipseSteps = 96;
/// @brief The points of a quarter turn of a rounded corner, or of a round join.
constexpr int cornerSteps = 10;

/// @brief A vector point as a pixel point.
/// @param point The point.
[[nodiscard]] Point pointOf(VectorPoint point) noexcept { return {point.x, point.y}; }

/// @brief Whether a handle sits on its anchor (so the curve is straight there).
/// @param handle The handle.
/// @param anchor The anchor.
[[nodiscard]] bool onAnchor(VectorPoint handle, VectorPoint anchor) noexcept {
	return std::abs(handle.x - anchor.x) < 1e-3f && std::abs(handle.y - anchor.y) < 1e-3f;
}

/// @brief Adds the points of one curve after its start: a cubic Bézier, or the end alone when it is straight.
/// @param from The anchor it leaves.
/// @param to The anchor it arrives at.
/// @param out Where the points go.
void addCurve(const PathPoint& from, const PathPoint& to, std::vector<Point>& out) {
	if(onAnchor(from.out, from.anchor) && onAnchor(to.in, to.anchor)) {
		out.push_back(pointOf(to.anchor));
		return;
	}
	const float span = std::hypot(from.out.x - from.anchor.x, from.out.y - from.anchor.y) +
	                   std::hypot(to.in.x - from.out.x, to.in.y - from.out.y) +
	                   std::hypot(to.anchor.x - to.in.x, to.anchor.y - to.in.y);
	const int steps = std::clamp(static_cast<int>(std::isfinite(span) ? span / 3.0f : 4.0f), 4, 64);
	for(int step = 1; step <= steps; ++step) {
		const float t = static_cast<float>(step) / static_cast<float>(steps), u = 1.0f - t;
		const float a = u * u * u, b = 3.0f * u * u * t, c = 3.0f * u * t * t, d = t * t * t;
		out.push_back({a * from.anchor.x + b * from.out.x + c * to.in.x + d * to.anchor.x,
		               a * from.anchor.y + b * from.out.y + c * to.in.y + d * to.anchor.y});
	}
}

/// @brief Adds an arc of an ellipse.
/// @param centre Its centre.
/// @param radiusX Its radius across.
/// @param radiusY Its radius down.
/// @param from The angle it starts at, in radians.
/// @param turn The angle it turns through.
/// @param steps Its segments.
/// @param out Where the points go (its start included).
void addArc(Point centre, float radiusX, float radiusY, float from, float turn, int steps, std::vector<Point>& out) {
	for(int step = 0; step <= steps; ++step) {
		const float angle = from + turn * static_cast<float>(step) / static_cast<float>(steps);
		out.push_back({centre.x + radiusX * std::cos(angle), centre.y + radiusY * std::sin(angle)});
	}
}

/// @brief Takes a coverage into another: the larger of the two at each pixel.
/// @param into The coverage that grows.
/// @param more The coverage added.
void unite(Coverage& into, const Coverage& more) {
	for(const auto& [place, tile] : more) {
		auto [found, added] = into.try_emplace(place, tile);
		if(added) continue;
		auto merged = std::make_shared<Tile>(*found->second);
		const auto source = tile->bytes();
		const auto target = merged->bytes();
		for(std::size_t index = 0; index < target.size(); ++index)
			target[index] = std::max(target[index], source[index]);
		found->second = std::move(merged);
	}
}

/// @brief A transparent image of the document's size, or a DocumentError.
/// @param width Its width.
/// @param height Its height.
/// @param format Its format.
/// @param limits The limits.
[[nodiscard]] std::shared_ptr<Image> blankImage(int width, int height, PixelFormat format, const Limits& limits) {
	try {
		return std::make_shared<Image>(width, height, format, limits);
	} catch(const std::invalid_argument& error) {
		throw DocumentError(error.what());
	}
}

/// @brief One line's sample of a glyph's coverage, bilinear, 0 outside its page.
/// @param pixels The page's texels.
/// @param side The page's side.
/// @param u Across, in texels.
/// @param v Down, in texels.
[[nodiscard]] float sampleCoverage(std::span<const std::uint8_t> pixels, int side, float u, float v) noexcept {
	const float x = u - 0.5f, y = v - 0.5f;
	const int left = static_cast<int>(std::floor(x)), top = static_cast<int>(std::floor(y));
	const float fx = x - static_cast<float>(left), fy = y - static_cast<float>(top);
	const auto at = [&](int column, int row) -> float {
		if(column < 0 || row < 0 || column >= side || row >= side) return 0.0f;
		return static_cast<float>(pixels[static_cast<std::size_t>(row) * static_cast<std::size_t>(side) +
		                                 static_cast<std::size_t>(column)]) /
		       255.0f;
	};
	const float topRow = at(left, top) * (1.0f - fx) + at(left + 1, top) * fx;
	const float bottomRow = at(left, top + 1) * (1.0f - fx) + at(left + 1, top + 1) * fx;
	return topRow * (1.0f - fy) + bottomRow * fy;
}

/// @brief The lines of a type layer's text.
/// @param text The text.
[[nodiscard]] std::vector<std::u32string> linesOf(const std::string& text) {
	std::vector<std::u32string> lines(1);
	for(const char32_t codepoint : codepointsOf(text)) {
		if(codepoint == U'\n') lines.emplace_back();
		else if(codepoint != U'\r') lines.back().push_back(codepoint);
	}
	return lines;
}

/// @brief How far tracking and kerning move each character of a line, and the line's end.
/// @param content The content: its size, tracking and kerning.
/// @param line The line.
/// @return For each code point the distance it moves right, in pixels, then the line's added width.
[[nodiscard]] std::vector<float> spacingOf(const LayerContent& content, const std::u32string& line) {
	std::vector<float> moved(line.size() + 1, 0.0f);
	if(content.tracking == 0.0f && content.kerning.empty()) return moved;
	std::map<std::pair<char32_t, char32_t>, float> pairs;
	for(const auto& [key, amount] : content.kerning)
		if(const std::u32string both = codepointsOf(key); both.size() == 2) pairs[{both[0], both[1]}] = amount;
	const float unit = content.size / 1000.0f;
	float total = 0.0f;
	for(std::size_t index = 1; index <= line.size(); ++index) {
		total += content.tracking * unit;
		if(index < line.size())
			if(const auto found = pairs.find({line[index - 1], line[index]}); found != pairs.end())
				total += found->second * unit;
		moved[index] = total;
	}
	moved.back() = line.empty() ? 0.0f : moved[line.size() - 1]; // no space after the last character
	return moved;
}

/// @brief The code point a glyph of shaped text starts, from where it is placed.
/// @param shaped The shaped text.
/// @param x The glyph's pen position.
/// @return Its index.
[[nodiscard]] std::size_t codepointAt(const Font::ShapedText& shaped, float x) {
	float start = 0.0f;
	for(std::size_t index = 0; index < shaped.advances.size(); ++index) {
		if(x < start + shaped.advances[index] * 0.5f) return index;
		start += shaped.advances[index];
	}
	return shaped.advances.empty() ? 0 : shaped.advances.size() - 1;
}

/// @brief Where a line starts across, after its alignment.
/// @param content The content.
/// @param width The line's width.
[[nodiscard]] float lineStart(const LayerContent& content, float width) noexcept {
	switch(content.align) {
	case TextAlign::center:
		return content.origin.x - width / 2.0f;
	case TextAlign::right:
		return content.origin.x - width;
	case TextAlign::left:
		break;
	}
	return content.origin.x;
}

} // namespace

std::vector<Point> flattenPath(std::span<const PathPoint> points, bool closed) {
	std::vector<Point> out;
	if(points.empty()) return out;
	out.push_back(pointOf(points.front().anchor));
	for(std::size_t index = 1; index < points.size(); ++index) addCurve(points[index - 1], points[index], out);
	if(closed && points.size() > 1) {
		addCurve(points.back(), points.front(), out);
		out.pop_back(); // back at the first point
	}
	return out;
}

std::vector<Point> shapeOutline(const LayerContent& content) {
	const float left = std::min(content.origin.x, content.corner.x),
	            right = std::max(content.origin.x, content.corner.x);
	const float top = std::min(content.origin.y, content.corner.y),
	            bottom = std::max(content.origin.y, content.corner.y);
	const Point centre{(left + right) / 2.0f, (top + bottom) / 2.0f};
	const float radiusX = (right - left) / 2.0f, radiusY = (bottom - top) / 2.0f;
	constexpr float pi = std::numbers::pi_v<float>;
	std::vector<Point> out;
	switch(content.shape) {
	case ShapeKind::rectangle: {
		const float radius = std::clamp(content.radius, 0.0f, std::min(radiusX, radiusY));
		if(radius <= 0.0f) return {{left, top}, {right, top}, {right, bottom}, {left, bottom}};
		addArc({right - radius, top + radius}, radius, radius, -pi / 2.0f, pi / 2.0f, cornerSteps, out);
		addArc({right - radius, bottom - radius}, radius, radius, 0.0f, pi / 2.0f, cornerSteps, out);
		addArc({left + radius, bottom - radius}, radius, radius, pi / 2.0f, pi / 2.0f, cornerSteps, out);
		addArc({left + radius, top + radius}, radius, radius, pi, pi / 2.0f, cornerSteps, out);
		return out;
	}
	case ShapeKind::ellipse:
		addArc(centre, radiusX, radiusY, 0.0f, 2.0f * pi, ellipseSteps, out);
		out.pop_back();
		return out;
	case ShapeKind::polygon: {
		const int sides = std::clamp(content.sides, 3, 64);
		addArc(centre, radiusX, radiusY, -pi / 2.0f, 2.0f * pi, sides, out);
		out.pop_back();
		return out;
	}
	case ShapeKind::path:
		return flattenPath(content.points, true);
	case ShapeKind::line:
		break;
	}
	return out;
}

Coverage strokeCoverage(int width, int height, std::span<const Point> points, bool closed, float strokeWidth,
                        const Limits& limits) {
	Coverage coverage;
	if(points.empty() || !(strokeWidth > 0.0f) || !std::isfinite(strokeWidth)) return coverage;
	if(points.size() > limits.polygonPoints)
		throw DocumentError("imaging: a stroke of " + std::to_string(points.size()) + " points, beyond the limit of " +
		                    std::to_string(limits.polygonPoints));
	const float half = strokeWidth / 2.0f;
	// Each point gets a round join: bound the pixels those discs cover, so a document can't stall the drawing
	if(constexpr double maxJoinPixels = 4e8;
	   static_cast<double>(points.size()) * (2.0 * half + 1.0) * (2.0 * half + 1.0) > maxJoinPixels)
		throw DocumentError("imaging: the stroke is too large to draw (its points times its width)");
	const std::size_t segments = closed ? points.size() : points.size() - 1;
	for(std::size_t index = 0; index < segments; ++index) {
		const Point from = points[index], to = points[(index + 1) % points.size()];
		const float dx = to.x - from.x, dy = to.y - from.y, length = std::hypot(dx, dy);
		if(!(length > 0.0f)) continue;
		const float nx = -dy / length * half, ny = dx / length * half;
		const std::array<Point, 4> quad{Point{from.x + nx, from.y + ny},
		                                {to.x + nx, to.y + ny},
		                                {to.x - nx, to.y - ny},
		                                {from.x - nx, from.y - ny}};
		unite(coverage, polygonCoverage(width, height, quad, limits));
	}
	if(half >= 1.0f) // round joins and caps; thinner strokes need none
		for(const Point point : points) {
			std::vector<Point> disc;
			addArc(point, half, half, 0.0f, 2.0f * std::numbers::pi_v<float>, 4 * cornerSteps, disc);
			disc.pop_back();
			unite(coverage, polygonCoverage(width, height, disc, limits));
		}
	return coverage;
}

void paintCoverage(Image& image, const Coverage& coverage, const Pixel& colour) {
	for(const auto& [place, tile] : coverage) {
		if(place.first < 0 || place.second < 0 || place.first >= image.columns() || place.second >= image.rows())
			continue;
		Tile& target = image.writableTile(place.first, place.second);
		const auto amounts = tile->bytes();
		for(int y = 0; y < tileSize; ++y)
			for(int x = 0; x < tileSize; ++x) {
				const std::uint8_t amount =
				    amounts[(static_cast<std::size_t>(y) * tileSize) + static_cast<std::size_t>(x)];
				if(amount == 0) continue;
				const float alpha = colour.alpha * static_cast<float>(amount) / 255.0f;
				const Pixel below = target.pixel(x, y);
				const float out = alpha + below.alpha * (1.0f - alpha);
				if(out <= 0.0f) continue;
				const auto mix = [&](float over, float under) {
					return (over * alpha + under * below.alpha * (1.0f - alpha)) / out;
				};
				target.setPixel(
				    x, y,
				    {mix(colour.red, below.red), mix(colour.green, below.green), mix(colour.blue, below.blue), out});
			}
	}
}

std::shared_ptr<Image> renderShape(const LayerContent& content, int width, int height, PixelFormat format,
                                   const Limits& limits) {
	auto image = blankImage(width, height, format, limits);
	if(content.shape == ShapeKind::path && content.points.size() > maxPathPoints)
		throw DocumentError("A shape has at most " + std::to_string(maxPathPoints) + " points");
	const std::vector<Point> outline = shapeOutline(content);
	if(content.fill.alpha > 0.0f && outline.size() >= 3)
		paintCoverage(*image, polygonCoverage(width, height, outline, limits), content.fill);
	if(content.stroke.alpha > 0.0f && content.strokeWidth > 0.0f) {
		if(content.shape == ShapeKind::line) {
			const std::array<Point, 2> line{pointOf(content.origin), pointOf(content.corner)};
			paintCoverage(*image, strokeCoverage(width, height, line, false, content.strokeWidth, limits),
			              content.stroke);
		} else {
			paintCoverage(*image, strokeCoverage(width, height, outline, true, content.strokeWidth, limits),
			              content.stroke);
		}
	}
	return image;
}

std::array<float, 4> textBounds(const LayerContent& content, const Font& font) {
	const std::vector<std::u32string> lines = linesOf(content.text);
	const float scale = content.size / std::max(font.pixelHeight(), 1.0f);
	const float advance = content.size * std::max(content.leading, 0.1f);
	float left = content.origin.x, right = content.origin.x;
	for(const std::u32string& line : lines) {
		const float width = font.shape(line).width * scale + spacingOf(content, line).back();
		const float start = lineStart(content, width);
		left = std::min(left, start);
		right = std::max(right, start + width);
	}
	const float bottom = content.origin.y + advance * static_cast<float>(lines.size() - 1) +
	                     std::max(font.lineHeight() * scale, content.size);
	return {left, content.origin.y, right, bottom};
}

std::shared_ptr<Image> renderText(const LayerContent& content, const Font& font, int width, int height,
                                  PixelFormat format, const Limits& limits) {
	auto image = blankImage(width, height, format, limits);
	if(content.text.size() > maxTextBytes)
		throw DocumentError("A type layer holds at most " + std::to_string(maxTextBytes) + " bytes of text");
	const std::vector<std::u32string> lines = linesOf(content.text);
	const float advance = content.size * std::max(content.leading, 0.1f);
	const float scale = content.size / std::max(font.pixelHeight(), 1.0f);
	float baseline = content.origin.y + font.ascent() * scale;
	for(const std::u32string& line : lines) {
		const Font::ShapedText& shaped = font.shape(line);
		const std::vector<float> spacing = spacingOf(content, line);
		const float start = lineStart(content, shaped.width * scale + spacing.back());
		for(const Font::ShapedGlyph& placed : shaped.glyphs) {
			const Font::Glyph& glyph = *placed.glyph;
			if(glyph.color) continue; // colour glyphs aren't drawn into a layer yet
			const int side = font.atlasSize(glyph.page);
			const auto pixels = font.atlasPixels(glyph.page);
			if(side <= 0 || pixels.empty()) continue;
			const float shift = spacing[std::min(codepointAt(shaped, placed.x), spacing.size() - 1)];
			const float x0 = start + shift + (placed.x + glyph.quad.left) * scale;
			const float y0 = baseline + (placed.y + glyph.quad.top) * scale;
			const float x1 = start + shift + (placed.x + glyph.quad.right) * scale;
			const float y1 = baseline + (placed.y + glyph.quad.bottom) * scale;
			if(!(x1 > x0) || !(y1 > y0)) continue;
			const float u0 = glyph.uv.left * static_cast<float>(side), v0 = glyph.uv.top * static_cast<float>(side);
			const float du = (glyph.uv.right - glyph.uv.left) * static_cast<float>(side) / (x1 - x0);
			const float dv = (glyph.uv.bottom - glyph.uv.top) * static_cast<float>(side) / (y1 - y0);
			const int left = std::max(0, static_cast<int>(std::floor(x0))),
			          right = std::min(width, static_cast<int>(std::ceil(x1)));
			const int top = std::max(0, static_cast<int>(std::floor(y0))),
			          bottom = std::min(height, static_cast<int>(std::ceil(y1)));
			for(int y = top; y < bottom; ++y)
				for(int x = left; x < right; ++x) {
					const float u = u0 + (static_cast<float>(x) + 0.5f - x0) * du;
					const float v = v0 + (static_cast<float>(y) + 0.5f - y0) * dv;
					const float amount = sampleCoverage(pixels, side, u, v);
					if(amount <= 0.0f) continue;
					const Pixel below = image->pixel(x, y);
					const float alpha = content.fill.alpha * amount;
					const float out = alpha + below.alpha * (1.0f - alpha);
					image->setPixel(x, y, {content.fill.red, content.fill.green, content.fill.blue, out});
				}
		}
		baseline += advance;
	}
	return image;
}

std::vector<VectorPath> textOutlines(const LayerContent& content, const Font& font, const std::string& name) {
	if(content.text.size() > maxTextBytes)
		throw DocumentError("A type layer holds at most " + std::to_string(maxTextBytes) + " bytes of text");
	const std::vector<Font::FaceSource> faces = font.faceSources();
	const float advance = content.size * std::max(content.leading, 0.1f);
	const float scale = content.size / std::max(font.pixelHeight(), 1.0f);
	float baseline = content.origin.y + font.ascent() * scale;
	std::vector<VectorPath> paths;
	for(const std::u32string& line : linesOf(content.text)) {
		const Font::ShapedText& shaped = font.shape(line);
		const std::vector<float> spacing = spacingOf(content, line);
		const float start = lineStart(content, shaped.width * scale + spacing.back());
		for(const Font::ShapedGlyph& placed : shaped.glyphs) {
			const std::optional<Font::GlyphSource> source = font.glyphSource(*placed.glyph);
			if(!source || source->face >= faces.size() || faces[source->face].color) continue;
			const Font::FaceSource& face = faces[source->face];
			const float x =
			    start + spacing[std::min(codepointAt(shaped, placed.x), spacing.size() - 1)] + placed.x * scale;
			const float y = baseline + placed.y * scale;
			for(std::vector<PathPoint>& contour :
			    detail::glyphContours(face.bytes, source->index, face.scale * scale)) {
				if(paths.size() >= maxPaths)
					throw DocumentError("The text has more than " + std::to_string(maxPaths) + " outlines");
				if(contour.size() > maxPathPoints)
					throw DocumentError("A glyph has more than " + std::to_string(maxPathPoints) + " anchors");
				for(PathPoint& point : contour)
					for(VectorPoint* moved : {&point.anchor, &point.in, &point.out}) {
						moved->x += x;
						moved->y += y;
					}
				paths.push_back({name, std::move(contour), true});
			}
		}
		baseline += advance;
	}
	return paths;
}

LayerContent movedContent(LayerContent content, float dx, float dy) {
	const auto move = [&](VectorPoint& point) {
		point.x += dx;
		point.y += dy;
	};
	move(content.origin);
	move(content.corner);
	for(PathPoint& point : content.points) {
		move(point.anchor);
		move(point.in);
		move(point.out);
	}
	return content;
}

} // namespace affresco::imaging
