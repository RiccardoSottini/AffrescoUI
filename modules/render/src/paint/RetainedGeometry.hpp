#pragma once

/// @file
/// What a panel drew last, kept until it changes: its quads, and the steps that put them in batches
/// (detail::PaintRecord), what that drawing depended on (detail::PaintKey), and how a morph presents it now.
/// Plain data: no OpenGL here.

#include "affresco/render/Color.hpp"
#include "affresco/render/Geometry.hpp"
#include "affresco/render/Material.hpp"
#include "affresco/render/Transform.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace affresco {

class Bitmap;
class SurfaceView;
class Font;

namespace detail {

/// What a quad is, for the fragment shader (the vertex's last field).
enum class QuadKind : std::uint16_t {
	plain = 0,      ///< A rectangle or a glyph of coverage.
	shape = 1,      ///< A rounded rectangle, an outline or a shadow.
	colorGlyph = 2, ///< A glyph from a colour page, or an image: its texels are its colours.
	/// A quarter of a material (Painter::drawMaterial()), and the kinds past it: material + its MaterialKind, where
	/// MaterialKind::None stands for glass drawn as its tint. Its outline is the rim and its blur the grain, in
	/// 4096ths. Paper, metal and matte take their tint as their colour, and their place in the material's rectangle as
	/// their texture coordinates; glass takes its tint opaque as its colour, and the tint's opacity as its first
	/// texture coordinate (its colour's alpha is then the presentations' opacity alone).
	material = 8,
};

/// The quad kind of a material's quarters (QuadKind::material).
/// @param kind The material's kind (0: glass drawn as its tint).
/// @return The vertex's kind.
constexpr std::uint16_t materialQuadKind(MaterialKind kind) noexcept {
	return static_cast<std::uint16_t>(static_cast<unsigned>(QuadKind::material) + static_cast<unsigned>(kind));
}

/// One vertex, 32 bytes, as the GPU reads it.
struct Vertex {
	float x, y;              ///< Position, in window units.
	std::uint16_t u, v;      ///< Texture coordinates, normalized by the GPU to [0, 1].
	std::uint8_t r, g, b, a; ///< Colour, normalized by the GPU to [0, 1].
	/// Shapes: how far inside the shape's nearest vertical and horizontal edges it is (negative outside).
	float insideX, insideY;
	/// Shapes: the corner's radius, the outline's width (0 for a filled shape) and the blur, in sixteenths of a
	/// window unit.
	std::uint16_t radius, outline, blur;
	std::uint16_t kind; ///< A QuadKind: plain quads skip the shape's work and ignore the shape's fields.
};
static_assert(sizeof(Vertex) == 32);

constexpr std::size_t verticesPerQuad = 4; ///< Corners.

/// What a step of a recorded drawing does to the frame's batches when it is replayed.
enum class PaintStep : std::uint8_t {
	fill,       ///< Rectangles and shapes: the current texture's white texel (a white texture if there is none yet).
	text,       ///< A text starts: carry on with its font's page in use, or its first page.
	glyphs,     ///< Glyphs of coverage from one atlas page of the text's font.
	colorGlyph, ///< A colour glyph from one colour page of the text's font.
	image,      ///< An image: its texture on the colour unit, next to the coverage page in use.
	surface,    ///< A GPU surface: drawn into its framebuffer if it changed, whose texture is then used as an image's.
	material,   ///< Paper, metal or matte (Painter::drawMaterial()): quads that keep their texture coordinates.
	/// Glass: its quads, drawn over a blurred copy of what the frame drew behind it so far when the frame blurs it
	/// (PaintRecord::glass at the step's page), else as its tint.
	backdrop,
};

/// One step of a recorded drawing, and the quads it adds.
struct PaintOp {
	PaintStep step = PaintStep::fill;     ///< What it does.
	std::uint32_t page = 0;               ///< glyphs, colorGlyph: the atlas page; backdrop: its PaintRecord::glass.
	const Font* font = nullptr;           ///< text, glyphs, colorGlyph: the font (alive while the panel holds it).
	std::uint32_t firstQuad = 0;          ///< Its first quad in the record's vertices.
	std::uint32_t quads = 0;              ///< Its quads (0 when all were clipped away: the step still changes batches).
	const Bitmap* bitmap = nullptr;       ///< image: the image (alive while the panel holds it).
	const SurfaceView* surface = nullptr; ///< surface: the panel showing it (alive while the record is).
};

/// What blurring a glass part needs besides its quads (PaintStep::backdrop).
struct GlassStep {
	float blur = 0.0f;       ///< How much what is behind blurs, in window units (MaterialLook::blur).
	float saturation = 1.0f; ///< The saturation of what is behind (MaterialLook::saturation).
	float refraction = 0.0f; ///< How much the rim bends what is behind (MaterialLook::refraction).
};

/// What a panel's paint() and paintOver() drew: the quads, already clipped, and the steps that place them in
/// batches. Replaying a record into a frame gives the batches and vertices drawing it directly gave, wherever the
/// panel falls in the frame (fills take the white texel of whatever texture is in use then).
struct PaintRecord {
	std::vector<Vertex> vertices; ///< 4 per quad; fills and shapes get their texture coordinates when replayed.
	std::vector<PaintOp> ops;     ///< The steps, in order.
	std::size_t overStart = 0;    ///< The first step of paintOver(), drawn after the children.
	std::optional<Rect> extent;   ///< What the quads cover, if any.
	bool shapes = false;          ///< A shape quad is in it: the frame needs the shader with shapes.
	bool color = false;           ///< A colour page or an image is in it: the frame needs the colour shader.
	bool materials = false;       ///< A material is in it: the frame needs the material shader.
	std::vector<GlassStep> glass; ///< Its glass parts, in order: what each backdrop step blurs.

	/// Empties it, keeping its capacity.
	void clear() noexcept {
		vertices.clear();
		ops.clear();
		overStart = 0;
		extent.reset();
		shapes = color = materials = false;
		glass.clear();
	}
};

/// What a record depended on besides the panel's own properties (whose changes call invalidate()): when it is
/// the same, the panel draws the same.
struct PaintKey {
	Rect frame;                   ///< The panel's frame.
	Rect bounds;                  ///< Its bounds: what clips paint().
	Rect outerClip;               ///< What clips its shadow: its parent's bounds, or the window.
	Vec2 scroll;                  ///< Its scroll offset (the scroll bar).
	Vec2 contentMin, contentMax;  ///< Its children's extent (the scroll bar).
	std::uint64_t generation = 0; ///< The window's paint generation (Window::invalidate() starts a new one).
	bool smooth = false;          ///< Drawn turned or skewed: its rectangles are shapes, so their edges stay smooth.
	float scale = 1.0f;           ///< The raster scale its text was drawn from (Font::rasterAt()).
	std::uint64_t look = 0;       ///< The version of the look it was drawn with (PanelGeometry::lookVersion); 0: none.

	/// Equal when every member is equal.
	bool operator==(const PaintKey&) const = default;
};

/// What a morph changes in a panel's own drawing (the look of its Presentation): recorded into its record, so a
/// change records that panel again, and only it.
struct PaintLook {
	std::optional<Rect> box{};          ///< Where its own paint goes instead of its frame (its children stay).
	std::optional<Color> background{};  ///< Its background instead of its own.
	std::optional<Color> foreground{};  ///< Its text's colour instead of the colours it draws text in.
	std::optional<Color> border{};      ///< Its border's colour instead of its own.
	std::optional<float> radius{};      ///< Its corners' radius instead of its own.
	std::optional<float> borderWidth{}; ///< Its border's width instead of its own.

	/// Equal when every member is equal.
	bool operator==(const PaintLook&) const = default;
};

/// What a panel keeps of its drawing, owned by the panel; the renderer fills it.
struct PanelGeometry {
	PaintRecord record;               ///< What it drew.
	PaintKey key;                     ///< What that depended on.
	bool recorded = false;            ///< record and key hold a drawing (the panel was shown when last refreshed).
	bool subtreeShapes = false;       ///< It or a descendant (not an overlay) is shown and has shapes.
	bool subtreeColor = false;        ///< It or a descendant (not an overlay) is shown and uses colour pages.
	bool subtreeMaterials = false;    ///< It or a descendant (not an overlay) is shown and draws a material.
	bool subtreeGlass = false;        ///< It or a descendant (not an overlay) is shown and draws glass.
	bool cached = false;              ///< It is shown and cached (Panel::setCached()): drawn as one colour quad.
	std::uint64_t id = 0;             ///< Unique among geometries: names its subtree's texture.
	std::uint64_t subtreeVersion = 0; ///< For a cached panel: changes when its subtree's drawing may have.
	Affine2 world;                    ///< Where its drawing goes on screen (Panel::worldTransform()) when refreshed.
	bool subtreeTransformed = false;  ///< A descendant (not an overlay) has a transform of its own.

	// How a morph presents it (Panel::presentation()), as last refreshed: the replay reads these, not the panel
	std::unique_ptr<PaintLook> look{}; ///< The look its record was drawn with; null when it has none.
	std::uint64_t lookVersion = 0;     ///< Changes with look; 0 when it has none (PaintKey::look).
	Vec2 offset{};                     ///< Its own offset, in its parent's space (already in world).
	float alpha = 1.0f;                ///< Its opacity, multiplied into its subtree's when replayed.
	bool flight = false;               ///< Drawn after the whole tree, clipped to the window only.
	bool presented = false;            ///< Its presentation was not idle: the replay reads the members above.
	bool subtreePresented = false;     ///< A descendant's (not an overlay's) was not idle.
};

/// Whether two rectangles overlap (touching edges don't).
/// @param a One.
/// @param b The other.
/// @return true if they share an area.
constexpr bool overlaps(const Rect& a, const Rect& b) noexcept {
	return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

/// The smallest rectangle holding both.
/// @param a One.
/// @param b The other.
/// @return Their union.
constexpr Rect unite(const Rect& a, const Rect& b) noexcept {
	return {a.left < b.left ? a.left : b.left, a.top < b.top ? a.top : b.top, a.right > b.right ? a.right : b.right,
	        a.bottom > b.bottom ? a.bottom : b.bottom};
}

/// Whether a rectangle lies inside another (edges included).
/// @param inner The one inside.
/// @param outer The other.
/// @return true if every point of inner is in outer.
constexpr bool inside(const Rect& inner, const Rect& outer) noexcept {
	return inner.left >= outer.left && inner.top >= outer.top && inner.right <= outer.right &&
	       inner.bottom <= outer.bottom;
}

/// The part of a rectangle inside another one.
/// @param rect The rectangle.
/// @param clip The other one.
/// @return The intersection; empty (right <= left or bottom <= top) if they don't overlap.
constexpr Rect intersect(const Rect& rect, const Rect& clip) noexcept {
	return {std::max(rect.left, clip.left), std::max(rect.top, clip.top), std::min(rect.right, clip.right),
	        std::min(rect.bottom, clip.bottom)};
}

/// The smallest rectangle holding a quad's vertices (a mesh's quads are any convex shape, not rectangles).
/// @param corners Its vertices.
/// @return Their bounds.
constexpr Rect boundsOf(std::span<const Vertex> corners) noexcept {
	Rect bounds{corners[0].x, corners[0].y, corners[0].x, corners[0].y};
	for(const Vertex& corner : corners.subspan(1)) bounds = unite(bounds, {corner.x, corner.y, corner.x, corner.y});
	return bounds;
}

/// Adds a rectangle to a damage region, kept as one rectangle.
/// @param damage The region; nullopt when empty.
/// @param rect What to add.
constexpr void addTo(std::optional<Rect>& damage, const Rect& rect) noexcept {
	if(!(rect.right > rect.left) || !(rect.bottom > rect.top)) return;
	damage = damage ? unite(*damage, rect) : rect;
}

} // namespace detail
} // namespace affresco
