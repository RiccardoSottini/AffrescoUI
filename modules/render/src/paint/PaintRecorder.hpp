#pragma once

/// @file
/// detail::PaintRecorder: the Painter a panel draws with; it records clipped quads and the steps that batch
/// them into a PaintRecord, which the renderer keeps and replays.

#include "paint/RetainedGeometry.hpp"

#include "affresco/render/Painter.hpp"

namespace affresco::detail {

/// Records what a panel draws: quads clipped to the panel (shadows to what clips the panel), their colours and
/// texture coordinates, and the batch steps between them. No OpenGL: glyphs are looked up (and rasterised into their
/// font's atlas), not uploaded. Text is laid out by its font and drawn from the font's raster at the record's scale
/// (Font::rasterAt()), so a record is for frames of that many pixels per unit.
///
/// Transparent quads and quads clipped to nothing are dropped, but the steps around them are kept, so replaying the
/// record changes the frame's batches exactly as drawing directly did.
class PaintRecorder final : public Painter {
public:
	/// Records into a record, from its current end.
	/// @param record The record; it must outlive the recorder.
	/// @param clip The panel's bounds: what clips its drawing.
	/// @param outerClip What clips the panel: where its shadow may fall.
	/// @param scale The framebuffer pixels per window unit of the frames it is for: what its text is rasterised at.
	/// @param look What a morph changes in the panel's drawing (Panel::paint() reads it through lookOf()), or null:
	/// its text is drawn in its foreground, and it may draw in its box as far as what clips the panel.
	PaintRecorder(PaintRecord& record, const Rect& clip, const Rect& outerClip, float scale = 1.0f,
	              const PaintLook* look = nullptr) noexcept
	    : record_(record), clip_(clipOf(clip, outerClip, look)), outerClip_(outerClip), shapeClip_(clip_),
	      scale_(scale), look_(look) {}

	/// What a morph changes in the drawing of the panel a painter draws now.
	/// @param painter The painter, a PaintRecorder or another.
	/// @return The recorder's look; an empty one (nothing changed) for any other painter or a recorder without one.
	[[nodiscard]] static const PaintLook& lookOf(const Painter& painter) noexcept;

	/// Keeps edges smooth for a panel drawn turned or skewed: rectangles become shapes (anti-aliased by
	/// distance, which a transform keeps), and shapes may reach a unit past the panel's own edges for their outer ramp
	/// (not past an edge something else clipped).
	/// @param frame The panel's frame.
	void smoothEdges(const Rect& frame) noexcept;

	void fillRect(const Rect& rect, Color color) override;
	void drawText(const Font& font, std::u32string_view text, Vec2 origin, Color color) override;
	void fillRoundedRect(const Rect& rect, const CornerRadii& radii, Color color) override;
	void fillGradient(const Rect& rect, const CornerRadii& radii, const Gradient& gradient) override;
	void strokeRoundedRect(const Rect& rect, const CornerRadii& radii, float width, Color color) override;
	void drawShadow(const Rect& rect, const CornerRadii& radii, const Shadow& shadow) override;
	void drawImage(const Bitmap& bitmap, const Rect& rect) override;
	void drawRoundedImage(const Bitmap& bitmap, const Rect& rect, const Rect& shape, const CornerRadii& radii) override;
	void drawSurface(const SurfaceView& view, const Rect& rect) override;
	void fillMesh(std::span<const MeshVertex> quads, Vec2 offset, Color color) override;
	/// Records a colour over a backdrop as four quarters of QuadKind::backdropColor, in a backdrop step of its own
	/// (even when nothing of it is shown, so a panel with a backdrop always has one).
	/// @param rect In window units.
	/// @param radii Its corners.
	/// @param color The colour laid over what is behind.
	/// @param backdrop The backdrop, clamped.
	void drawBackdrop(const Rect& rect, const CornerRadii& radii, Color color, const Backdrop& backdrop) override;

private:
	/// How a shape is drawn.
	struct ShapeStyle {
		Color color;          ///< Its colour.
		float outline = 0.0f; ///< The width of its outline, inside its edges; 0 fills it.
		float blur = 0.0f;    ///< How soft its edges are (see Shadow::blur); 0 anti-aliases them.
	};

	/// A quarter of a shape: the part nearest one of its corners.
	struct Quarter {
		Rect piece;                     ///< The area it covers, from the shape's centre to past its corner.
		float radius = 0.0f;            ///< The corner's radius.
		bool left = false, top = false; ///< Which edges are nearest: left or right, top or bottom.
	};

	/// What clips a panel's drawing.
	/// @param clip Its bounds.
	/// @param outerClip What clips the panel.
	/// @param look Its look, or null.
	/// @return Its bounds, joined by the part of its look's box inside what clips the panel.
	[[nodiscard]] static Rect clipOf(const Rect& clip, const Rect& outerClip, const PaintLook* look) noexcept;
	/// Cuts a shape into its quarters (see pushShape()).
	/// @param rect The shape.
	/// @param radii Its corners; each is clamped to half the shorter side.
	/// @param margin How far past the shape's edges they reach.
	/// @return Top-left, top-right, bottom-right, bottom-left.
	[[nodiscard]] static std::array<Quarter, 4> quartersOf(const Rect& rect, const CornerRadii& radii,
	                                                       float margin) noexcept;
	/// Starts a step.
	/// @param step What it does.
	/// @param font Its font, for text steps.
	/// @param page Its atlas page, for glyph steps.
	void beginStep(PaintStep step, const Font* font = nullptr, std::uint32_t page = 0);
	/// Clips a quad to the panel (adjusting its texture coordinates) and adds it to the current step.
	/// @param rect The quad.
	/// @param uv Its texture coordinates (fills get theirs when replayed).
	/// @param color Its colour; transparent quads are dropped.
	/// @param kind What it is: a plain quad or a colour glyph.
	void pushQuad(const Rect& rect, const Rect& uv, Color color, QuadKind kind = QuadKind::plain);
	/// Adds a rounded rectangle, an outline or a shadow, as four quarters.
	/// @param rect The shape.
	/// @param radii Its corners; each is clamped to half the shorter side.
	/// @param style How it is drawn; transparent shapes are dropped.
	/// @param clip What it is clipped to.
	void pushShape(const Rect& rect, const CornerRadii& radii, const ShapeStyle& style, const Rect& clip);
	/// Clips one quarter of a shape and adds it to the current step.
	/// @param rect The whole shape.
	/// @param quarter The quarter.
	/// @param style How it is drawn, with the outline already clamped.
	/// @param clip What it is clipped to.
	void pushQuarter(const Rect& rect, const Quarter& quarter, const ShapeStyle& style, const Rect& clip);
	/// Adds a gradient's piece: one quarter of a rounded shape (or a whole rectangle), cut where its colours
	/// change (a linear gradient's stops, a radial one's cells), each part's corners taking the gradient's colours.
	/// @param rect The whole shape.
	/// @param quarter The piece, already clipped; its radius and nearest edges for a shape.
	/// @param gradient The gradient.
	/// @param kind A shape, or a plain rectangle.
	void pushGradientPiece(const Rect& rect, const Quarter& quarter, const Gradient& gradient, QuadKind kind);
	/// Clips a mesh's quad to the panel and adds what is left, as one quad or a fan of quads.
	/// @param corners Its 4 corners, already moved to window units.
	/// @param color Its colour, before the corners' coverage.
	void pushMeshQuad(const std::array<MeshVertex, 4>& corners, Color color);
	/// Adds a quarter of a colour over a backdrop.
	/// @param rect The rectangle.
	/// @param quarter The quarter, with room for its anti-aliased edge.
	/// @param color The colour.
	void pushBackdropQuarter(const Rect& rect, const Quarter& quarter, Color color);
	/// Adds four vertices to the current step and its quad to the extent.
	/// @param corners Top-left, top-right, bottom-right, bottom-left.
	void addQuad(const std::array<Vertex, 4>& corners);

	PaintRecord& record_; ///< Not owning.
	Rect clip_;           ///< The panel's bounds.
	Rect outerClip_;      ///< What clips the panel.
	Rect shapeClip_;      ///< What clips its shapes: its bounds, or a unit more where smoothEdges() allows.
	float scale_ = 1.0f;  ///< Framebuffer pixels per window unit: see the constructor.
	bool smooth_ = false; ///< smoothEdges() was called: rectangles are drawn as shapes.
	const PaintLook* look_ = nullptr; ///< What a morph changes in the drawing; null for nothing. Not owning.
};

} // namespace affresco::detail
