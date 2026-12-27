#pragma once

/// @file
/// html::DrawingPainter: a Painter whose calls become shapes (SVG) and boxes, for the parts that draw themselves.

#include "affresco/render/Painter.hpp"

#include "Builder.hpp"

#include <cstddef>
#include <vector>

namespace affresco::html {

/// Turns what a panel paints into elements: rectangles, paths and texts as shapes of drawings; pictures as canvases;
/// gradients, shadows and backdrops as boxes. They keep the order they were painted in.
class DrawingPainter final : public Painter {
public:
	/// A painter for a panel.
	/// @param builder What gives ids, fonts and pictures.
	/// @param panel The panel: its frame's corner is the shapes' origin.
	/// @param first The number of its first part (Target::index): two drawings of a panel have ranges of their own.
	DrawingPainter(Builder& builder, const Panel& panel, std::size_t first = 100);

	/// Whether the panel painted more than a page should hold (PageReader::shapesAtMost).
	[[nodiscard]] bool full() const noexcept { return full_; }
	/// What was painted.
	/// @return The elements; the painter has none left.
	[[nodiscard]] std::vector<Element> take();

	/// Adds a rectangle. @param rect The rectangle. @param color Its colour.
	void fillRect(const Rect& rect, Color color) override;
	/// Adds a line of text. @param font Its font. @param text The text. @param origin Its baseline's left end.
	/// @param color Its colour.
	void drawText(const Font& font, std::u32string_view text, Vec2 origin, Color color) override;
	/// Adds a picture. @param bitmap The picture. @param rect Where it goes.
	void drawImage(const Bitmap& bitmap, const Rect& rect) override;
	/// Adds a rounded rectangle. @param rect The rectangle. @param radii Its corners. @param color Its colour.
	void fillRoundedRect(const Rect& rect, const CornerRadii& radii, Color color) override;
	/// Adds a box with a gradient. @param rect The box. @param radii Its corners. @param gradient The gradient.
	void fillGradient(const Rect& rect, const CornerRadii& radii, const Gradient& gradient) override;
	/// Adds an outline. @param rect The rectangle. @param radii Its corners. @param width Its thickness.
	/// @param color Its colour.
	void strokeRoundedRect(const Rect& rect, const CornerRadii& radii, float width, Color color) override;
	/// Adds a box with a shadow. @param rect The box. @param radii Its corners. @param shadow The shadow.
	void drawShadow(const Rect& rect, const CornerRadii& radii, const Shadow& shadow) override;
	/// Adds a mesh as the outline where its coverage is one half. @param quads The quads. @param offset Added to every
	/// position. @param color Its colour.
	void fillMesh(std::span<const MeshVertex> quads, Vec2 offset, Color color) override;

private:
	/// A new shape, in the drawing on top.
	/// @param tag Its tag.
	/// @param color Its fill.
	/// @return It, or nullptr when the page is full.
	Element* shape(Tag tag, Color color);
	/// A new box over what was painted.
	/// @param tag Its tag.
	/// @param rect Where, in window units.
	/// @param radii Its corners.
	/// @return It.
	Element& box(Tag tag, const Rect& rect, const CornerRadii& radii);

	Builder& builder_;          ///< See the constructor.
	const Panel& panel_;        ///< The panel.
	std::size_t first_;         ///< See the constructor.
	Vec2 origin_;               ///< Its frame's corner.
	std::vector<Element> made_; ///< What was painted.
	std::size_t shapes_ = 0;    ///< How many shapes it is.
	std::size_t dataBytes_ = 0; ///< The path data so far, in bytes.
	bool full_ = false;         ///< See full().
};

} // namespace affresco::html
