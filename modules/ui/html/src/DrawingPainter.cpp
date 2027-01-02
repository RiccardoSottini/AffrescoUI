/// @file
/// html::DrawingPainter: Painter calls as shapes and boxes.

#include "DrawingPainter.hpp"

#include "affresco/render/Bitmap.hpp"
#include "affresco/render/Window.hpp"

#include "affresco/core/Utf8.hpp"

#include "Css.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <utility>

namespace affresco::html {

namespace {

/// The most path data a part's drawing may have, in bytes.
constexpr std::size_t dataAtMost = std::size_t{2} << 20;

/// The part of a quad that is covered by a half or more.
/// @param quad Its 4 vertices.
/// @param polygon Where its corners go.
/// @return How many corners it has.
std::size_t coveredHalf(std::span<const MeshVertex> quad, std::array<Vec2, 8>& polygon) noexcept {
	std::size_t count = 0;
	for(std::size_t i = 0; i < 4; ++i) {
		const MeshVertex &p = quad[i], &q = quad[(i + 1) % 4];
		const bool in = p.coverage >= 0.5f;
		if(in) polygon[count++] = p.position;
		if(in == (q.coverage >= 0.5f)) continue;
		const float t = (0.5f - p.coverage) / (q.coverage - p.coverage);
		polygon[count++] = {p.position.x + (q.position.x - p.position.x) * t,
		                    p.position.y + (q.position.y - p.position.y) * t};
	}
	return count;
}

/// Twice a polygon's area, by the way it turns.
/// @param points Its corners.
/// @return Positive one way, negative the other.
float turnedArea(std::span<const Vec2> points) noexcept {
	float area = 0.0f;
	for(std::size_t i = 0; i < points.size(); ++i) {
		const Vec2 p = points[i], q = points[(i + 1) % points.size()];
		area += p.x * q.y - q.x * p.y;
	}
	return area;
}

} // namespace

DrawingPainter::DrawingPainter(Builder& builder, const Panel& panel, std::size_t first)
    : builder_(builder), panel_(panel), first_(first), origin_{panel.frame().left, panel.frame().top} {}

std::vector<Element> DrawingPainter::take() { return std::move(made_); }

Element* DrawingPainter::shape(Tag tag, Color color) {
	full_ = full_ || ++shapes_ > PageReader::shapesAtMost || dataBytes_ > dataAtMost;
	if(full_ || color.a <= 0.0f) return nullptr;
	if(made_.empty() || made_.back().tag != Tag::Drawing) {
		Element& drawing = made_.emplace_back(builder_.part(Tag::Drawing, panel_, Target::Kind::Other, first_));
		drawing.attributes.set(Attribute::Hidden, "true");
		Builder::placeAt(drawing, {});
		drawing.styles.set(Style::Width, css::px(panel_.frame().width()));
		drawing.styles.set(Style::Height, css::px(panel_.frame().height()));
	}
	Element& made =
	    made_.back().children.emplace_back(builder_.part(tag, panel_, Target::Kind::Other, first_ + shapes_));
	made.attributes.set(Attribute::Fill, css::color(color));
	return &made;
}

Element& DrawingPainter::box(Tag tag, const Rect& rect, const CornerRadii& radii) {
	Element& made = made_.emplace_back(builder_.part(tag, panel_, Target::Kind::Other, first_ + ++shapes_));
	Builder::placeAt(made, {rect.left - origin_.x, rect.top - origin_.y, 0.0f, 0.0f});
	made.styles.set(Style::Width, css::px(rect.width()));
	made.styles.set(Style::Height, css::px(rect.height()));
	if(!radii.isSquare()) made.styles.set(Style::Radius, css::radius(radii));
	made.attributes.set(Attribute::Hidden, "true");
	return made;
}

void DrawingPainter::fillRect(const Rect& rect, Color color) { fillRoundedRect(rect, {}, color); }

void DrawingPainter::fillRoundedRect(const Rect& rect, const CornerRadii& radii, Color color) {
	if(rect.width() <= 0.0f || rect.height() <= 0.0f) return;
	Element* made = shape(Tag::Rectangle, color);
	if(!made) return;
	made->attributes.set(Attribute::X, css::number(rect.left - origin_.x));
	made->attributes.set(Attribute::Y, css::number(rect.top - origin_.y));
	made->attributes.set(Attribute::Width, css::number(rect.width()));
	made->attributes.set(Attribute::Height, css::number(rect.height()));
	const float radius = std::max({radii.topLeft, radii.topRight, radii.bottomLeft, radii.bottomRight});
	if(radius > 0.0f) made->attributes.set(Attribute::RadiusX, css::number(radius));
}

void DrawingPainter::strokeRoundedRect(const Rect& rect, const CornerRadii& radii, float width, Color color) {
	if(color.a <= 0.0f || width <= 0.0f || rect.width() <= width || rect.height() <= width) return;
	const float half = width / 2.0f; // SVG strokes the middle of the line
	const Rect middle{rect.left + half, rect.top + half, rect.right - half, rect.bottom - half};
	const std::size_t before = shapes_;
	const auto inside = [half](float radius) { return std::max(0.0f, radius - half); };
	fillRoundedRect(
	    middle, {inside(radii.topLeft), inside(radii.topRight), inside(radii.bottomRight), inside(radii.bottomLeft)},
	    color);
	if(full_ || shapes_ == before) return;
	Values<Attribute>& attributes = made_.back().children.back().attributes;
	attributes.set(Attribute::Fill, "none");
	attributes.set(Attribute::Stroke, css::color(color));
	attributes.set(Attribute::StrokeWidth, css::number(width));
}

void DrawingPainter::drawText(const Font& font, std::u32string_view text, Vec2 origin, Color color) {
	if(text.find_first_not_of(U' ') == std::u32string_view::npos) return;
	Element* made = shape(Tag::Text, color);
	if(!made) return;
	made->attributes.set(Attribute::X, css::number(origin.x - origin_.x));
	made->attributes.set(Attribute::Y, css::number(origin.y - origin_.y));
	builder_.setFont(*made, font, panel_.window() ? panel_.window()->defaultFont() : nullptr);
	if(font.style().bold) { // as thick as Style::Stroke makes a text of the page
		made->attributes.set(Attribute::Stroke, css::color(color));
		made->attributes.set(Attribute::StrokeWidth, std::string(css::boldShare));
	}
	builder_.write(font, text);
	made->text = detail::toUtf8(text);
	dataBytes_ += made->text.size();
}

void DrawingPainter::drawImage(const Bitmap& bitmap, const Rect& rect) {
	if(full_) return;
	// The picture belongs to the panel, which keeps it while the page shows it
	const std::shared_ptr<const Bitmap> shared(std::shared_ptr<void>(), &bitmap);
	Element& made = box(Tag::Canvas, rect, {});
	made.attributes.set(Attribute::Image, builder_.picture(shared));
}

void DrawingPainter::fillGradient(const Rect& rect, const CornerRadii& radii, const Gradient& gradient) {
	if(!full_) box(Tag::Span, rect, radii).styles.set(Style::BackgroundImage, css::gradient(gradient));
}

void DrawingPainter::drawShadow(const Rect& rect, const CornerRadii& radii, const Shadow& shadow) {
	if(!full_ && shadow.isVisible()) box(Tag::Span, rect, radii).styles.set(Style::Shadow, css::shadow(shadow));
}

void DrawingPainter::fillMesh(std::span<const MeshVertex> quads, Vec2 offset, Color color) {
	if(color.a <= 0.0f) return;
	const Vec2 moved{offset.x - origin_.x, offset.y - origin_.y};
	std::string data;
	std::array<Vec2, 8> polygon{};
	for(std::size_t quad = 0; quad + 3 < quads.size() && data.size() <= dataAtMost; quad += 4) {
		const std::size_t count = coveredHalf(quads.subspan(quad, 4), polygon);
		if(count < 3) continue;
		// All turning one way, so that a nonzero fill of them is the shape
		if(turnedArea(std::span(polygon).first(count)) < 0.0f)
			std::reverse(polygon.begin(), polygon.begin() + static_cast<std::ptrdiff_t>(count));
		for(std::size_t i = 0; i < count; ++i)
			data +=
			    (i == 0 ? "M" : "L") + css::number(polygon[i].x + moved.x) + " " + css::number(polygon[i].y + moved.y);
		data += 'Z';
	}
	if(data.empty()) return;
	dataBytes_ += data.size();
	if(Element* made = shape(Tag::Path, color)) made->attributes.set(Attribute::PathData, std::move(data));
}

} // namespace affresco::html
