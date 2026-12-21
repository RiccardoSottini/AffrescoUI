#pragma once

/// @file
/// gl::QuadRenderer: draws a panel tree as batched, textured quads, from the panels' retained geometry.

#include "paint/GeometryCache.hpp"
#include "paint/GlassParts.hpp"
#include "paint/Renderer.hpp"
#include "paint/RetainedGeometry.hpp"
#include "gl/Backdrop.hpp"
#include "gl/GlObjects.hpp"
#include "gl/ImageTextures.hpp"
#include "gl/Stencil.hpp"
#include "gl/surfaces/Surfaces.hpp"
#include "gl/SubtreeTextures.hpp"

#include "detail/ShrinkAfterPeak.hpp"
#include "detail/TextureLimits.hpp"

#include "affresco/render/Font.hpp"
#include "affresco/render/Morph.hpp"
#include "affresco/render/Transform.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace affresco {
class Panel;
}

namespace affresco::gl {

/// Draws a panel tree as textured quads: one buffer upload per frame, one draw call per texture switch.
///
/// Each panel's drawing is recorded once (detail::PaintRecorder) and kept with the panel until it changes
/// (detail::GeometryCache); a frame replays the records in tree order into batches. Replaying a record changes the
/// batches exactly as drawing directly did, so a frame has the batches, vertices and pixels it always had. A frame
/// may be drawn only within a region (the damage): records and quads wholly outside it are left out, the batches
/// still switch where they would, and the caller clips the drawing to the region (scissor).
///
/// Solid rectangles sample a white texel of the current texture, so rectangles and text share a batch: a frame using
/// a single font is a single draw call, while its glyphs fit the font's first atlas page (Latin-1 always does). Colour
/// glyphs (emoji) sample a second texture, the font's colour page, bound next to it: they share the batch too.
///
/// Rounded rectangles, outlines and shadows are white-texel quads too, in the same batch: each vertex also carries a
/// signed-distance description of its shape, from which the fragment shader computes an anti-aliased (or blurred)
/// coverage. Other quads are marked as not shapes and skip that work. A frame without shapes is drawn with a shader
/// that has no shape code at all, so it keeps exactly the pixels it had before shapes existed, on every driver; the
/// same goes for colour glyphs. Which of them a frame has is known for the whole frame, even one drawn in a region.
///
/// Images (an image step of a record) are colour quads too: their texture (an image page, or the image's own) is bound
/// where a font's colour page would be, next to the batch's coverage page, so text, rectangles and images from one
/// image page share a batch. Their texels are premultiplied, as colour glyphs' are.
///
/// The textures of a font's atlas pages are kept while the font lives, and freed by the first frame after it is gone;
/// so are an image's (ImageTextures).
///
/// A morph's presentations (Panel::presentation()) are drawn from the geometry: an offset is in each record's
/// transform, so it moves a drawing without recording it again; an opacity is multiplied into each quad's alpha as it
/// is replayed; a panel in flight is replayed after its tree, clipped to the window only; and the ghosts (pieces of
/// the before picture, detail::Frame::ghosts) are quads of that picture.
///
/// Materials (Painter::drawMaterial()) are drawn by a fifth shader, which a frame uses only when it has one, lit by the
/// frame's light. Glass the frame blurs (detail::GlassParts) is a batch of its own: the batches before it are drawn,
/// what they drew behind it is copied and blurred (Backdrop), and the glass samples that. Other glass draws its tint.
class QuadRenderer final {
public:
	/// Compiles the shaders and sets up the vertex layout, in the current context.
	/// @throws std::runtime_error If the shader fails.
	QuadRenderer();

	/// Brings the geometry of a frame's panels up to date (detail::GeometryCache::refresh()).
	/// @param frame The frame, laid out.
	/// @param pixelScale Framebuffer pixels per window unit of what the frame is drawn into: its text's raster scale.
	/// @return The damage found, and the shaders the frame needs.
	[[nodiscard]] detail::Refreshed refresh(const detail::Frame& frame, float pixelScale = 1.0f) {
		return cache_.refresh(frame, pixelScale);
	}

	/// Draws a refreshed frame into the current framebuffer, whose viewport, blending and clearing are set.
	/// @param frame The frame.
	/// @param region Only what lies in it, in window units; std::nullopt for everything.
	/// @param shapes Whether the frame has shapes (from refresh()).
	/// @param color Whether the frame has colour glyphs (from refresh()).
	/// @param materials Whether the frame has materials (from refresh()).
	/// @pre findGlass() found the frame's glass, if it has any.
	void draw(const detail::Frame& frame, const std::optional<Rect>& region, bool shapes, bool color,
	          bool materials = false);

	/// Finds which of a refreshed frame's glass it blurs (detail::findGlass()), for draw() and glassReaches(), and
	/// takes the frame's light.
	/// @param frame The frame.
	/// @param canvas Whether it is drawn into a canvas: drawn straight into the window, no glass is blurred.
	/// @param glass Whether the frame has glass (from refresh()): if not, it has none to find.
	void findGlass(const detail::Frame& frame, bool canvas, bool glass);

	/// What the glass findGlass() found reaches: for each blurred part, its box on screen and what its blur reads
	/// around it, within the window. Drawing any of it draws all of it, so that the blur reads only what the frame
	/// drew afresh. A frame drawn in a region must hold each wholly or not touch it.
	/// @param frame The frame, refreshed.
	/// @return The reaches, in window units.
	[[nodiscard]] std::vector<Rect> glassReaches(const detail::Frame& frame) const;

	/// Draws a frame from nothing: records every shown panel afresh into records of its own, and keeps nothing.
	/// What a frame drawn from the retained geometry must look like.
	/// @param frame The frame, laid out.
	void drawFromScratch(const detail::Frame& frame);

	/// Sets the before picture the ghosts of the frames to come draw from (detail::Frame::ghosts).
	/// @param texture Its texture, a copy of the framebuffer, opaque, bottom row first; 0: none, so no ghost is drawn.
	/// @param size The size of the frame it was taken from, in window units.
	void setBeforePicture(GLuint texture, Vec2 size) noexcept {
		before_ = texture;
		beforeSize_ = size;
	}

	/// Refreshes and draws a whole frame: a tree, its overlays and the tooltip.
	/// @param root The tree, laid out.
	/// @param overlays Overlay panels, in drawing order (they are skipped inside the tree).
	/// @param tooltip The tooltip to draw last, or nullptr.
	/// @param width Window width, in window units.
	/// @param height Window height, in window units.
	void draw(Panel& root, std::span<Panel* const> overlays, Panel* tooltip, int width, int height);

	/// How many draw calls the last frame made.
	[[nodiscard]] std::size_t drawCalls() const noexcept { return drawCalls_; }
	/// What the last frame did with the materials.
	[[nodiscard]] const detail::MaterialCounts& materialCounts() const noexcept { return materialCounts_; }
	/// How many quads the last frame drew.
	[[nodiscard]] std::size_t quadsDrawn() const noexcept { return vertices_.size() / detail::verticesPerQuad; }
	/// How many fonts have textures on the GPU now.
	[[nodiscard]] std::size_t fontsOnGpu() const noexcept { return fontTextures_.size(); }
	/// The largest texture and renderbuffer sides the driver allows, read once when it was created.
	[[nodiscard]] const detail::TextureLimits& limits() const noexcept { return limits_; }

private:
	/// A run of quads drawn with the same texture.
	struct Batch {
		GLuint texture;             ///< The texture.
		Vec2 white;                 ///< Its white texel.
		std::size_t firstQuad;      ///< First quad of the run.
		std::size_t quadCount;      ///< Quads in the run.
		const Font* font = nullptr; ///< The font whose atlas page the texture holds, if any; alive for the frame.
		std::uint32_t page = 0;     ///< That page.
		GLuint colorTexture = 0; ///< What its colour quads sample: a font's colour page or an image's texture; 0: none.
		const Font* colorFont = nullptr; ///< The font whose colour page colorTexture is; nullptr for an image.
		std::uint32_t colorPage = 0;     ///< That colour page.
		ClipStep clip = ClipStep::none;  ///< push or pop: its one quad is a stencil clip, not colour.
		std::size_t backdrop = 0;        ///< Glass: 1 + its job in glassJobs_, run before it is drawn; 0: none.
	};

	/// What blurring a glass part needs when its batch is drawn.
	struct GlassJob {
		PixelRect area{};        ///< What is copied from behind it, in framebuffer pixels counted from the bottom.
		float sigma = 0.0f;      ///< The blur's standard deviation, in framebuffer pixels.
		int factor = 2;          ///< How much smaller the copy is made: 2, or 4 for a blur past 16 units.
		float saturation = 1.0f; ///< The saturation of what is behind.
		float refraction = 0.0f; ///< How much its rim bends what is behind.
	};

	/// The uniforms of the material shader.
	struct MaterialUniforms {
		GLint backdropArea = -1;  ///< uBackdropArea.
		GLint backdropLimit = -1; ///< uBackdropLimit.
		GLint glass = -1;         ///< uGlass.
		GLint light = -1;         ///< uLight.
		GLint pixelOrigin = -1;   ///< uPixelOrigin.
	};

	/// A font's atlas page on the GPU.
	struct PageTexture {
		Texture texture;       ///< The texture.
		std::uint64_t version; ///< The page's Font::atlasVersion() it holds.
	};

	/// A font's atlas pages on the GPU.
	struct FontTextures {
		std::weak_ptr<const Font> font;                ///< The font: once it is gone, so are its textures.
		std::array<std::vector<PageTexture>, 2> pages; ///< By AtlasKind, then page.
	};

	/// A panel in flight, set aside to be replayed after its tree (replayFlights()).
	struct Flight {
		const Panel* panel = nullptr; ///< The panel.
		float alpha = 1.0f;           ///< The opacity its tree started at (treeAlpha_).
	};
	/// A panel in flight met while drawing from scratch (scratchFlights()).
	struct ScratchFlight {
		const Panel* panel = nullptr; ///< The panel.
		Rect outerClip{};             ///< What clips its record (detail::outerClipOf()).
		std::size_t depth = 0;        ///< Its depth, which picks its scratch record.
		Affine2 parentWorld{};        ///< Where its parent's drawing goes on screen.
		float alpha = 1.0f;           ///< The opacity its tree started at (treeAlpha_).
	};

	/// Takes the frame's size and its framebuffer's, empties the quads and batches, and frees the textures of
	/// fonts that are gone.
	/// @param frame The frame about to be drawn.
	void startFrame(const detail::Frame& frame);
	/// Replays a panel's record, then its children's (pre-order: later ones land on top), then the rest of its
	/// record. Hidden subtrees, and subtrees wholly outside the region, are left out.
	/// @param panel The subtree's root.
	void replayTree(const Panel& panel);
	/// Replays a tree with its presentations: the tree, the ghosts drawn under the flights, then the panels in
	/// flight. The ghosts in flight come last of all, after the overlays and the tooltip (draw()).
	/// @param panel The tree's root.
	/// @param ghosts The frame's ghosts, drawn only after the root tree (not an overlay's).
	void replayPresentedTree(const Panel& panel, std::span<const Ghost> ghosts);
	/// Replays a child whose presentation is not idle: sets it aside if it is in flight, else replays its subtree
	/// at its opacity, clipped to its parent's bounds on screen when it moves out of them.
	/// @param parent Its parent.
	/// @param child The child.
	/// @param parentWorld Where the parent's drawing goes on screen.
	void replayPresented(const Panel& parent, const Panel& child, const Affine2& parentWorld);
	/// Replays the panels in flight set aside since the last call, in tree order: after the rest, unclipped.
	void replayFlights();
	/// Adds the ghosts of one kind: quads of the before picture, at their opacity. The picture is the whole window
	/// as it was, overlays included: the ghosts in flight go over everything, or an overlay's scrim would darken
	/// them twice and the frame's overlays would show through the cross-fade.
	/// @param ghosts The frame's ghosts.
	/// @param flight Those in flight, or the others.
	void addGhosts(std::span<const Ghost> ghosts, bool flight);
	/// Whether a child must be clipped to its parent's bounds on screen with the stencil: it is turned or skewed by
	/// its own transform, or its own offset moves it, or what overflows it, out of them.
	/// @param parent Its parent.
	/// @param child The child.
	/// @param offset Its presentation's offset.
	/// @param reach What it reaches on screen, moved.
	/// @param parentWorld Where the parent's drawing goes on screen.
	/// @return true if so.
	[[nodiscard]] static bool needsClip(const Panel& parent, const Panel& child, Vec2 offset, const Rect& reach,
	                                    const Affine2& parentWorld) noexcept;
	/// Replays a shown panel's record and its children's, as replayTree() does once it has checked them.
	/// @param panel The subtree's root.
	/// @param record Its record.
	void replayContent(const Panel& panel, const detail::PaintRecord& record);
	/// Adds a cached subtree as one quad of its texture, drawing the subtree into it first if it changed.
	/// @param panel The subtree's root, shown and cached.
	/// @param geometry Its geometry.
	/// @return false if it has no texture (over the budget): the caller draws it directly.
	bool replayCached(const Panel& panel, const detail::PanelGeometry& geometry);
	/// Draws a subtree into its texture, in a pass of its own: the frame's quads and batches so far are set
	/// aside, then put back.
	/// @param panel The subtree's root.
	/// @param geometry Its geometry.
	/// @param entry Its texture.
	/// @param area Where it is in the framebuffer.
	void renderCached(const Panel& panel, const detail::PanelGeometry& geometry, SubtreeTextures::Entry& entry,
	                  const SubtreeArea& area);
	/// Submits the quads of a pass into a subtree's texture, then gives the frame's framebuffer back.
	/// @param geometry The subtree's geometry: which shaders it needs.
	/// @param entry Its texture.
	/// @param area Where it is in the framebuffer.
	void submitInto(const detail::PanelGeometry& geometry, SubtreeTextures::Entry& entry, const SubtreeArea& area);
	/// Records a panel afresh, replays it and its children the same way (drawFromScratch()).
	/// @param panel The subtree's root.
	/// @param outerClip What clips it: its parent's bounds, or the window.
	/// @param depth Its depth, which picks its scratch record.
	/// @param parentWorld Where its parent's drawing goes on screen (the identity for roots and overlays).
	/// @param parent Its parent, when its presentation may move it out of its parent's clip (scratchPresented());
	/// else null.
	void scratchTree(const Panel& panel, const Rect& outerClip, std::size_t depth, const Affine2& parentWorld,
	                 const Panel* parent = nullptr);
	/// Records a panel afresh into its scratch record (drawFromScratch()), with its look when the frame is presented.
	/// @param panel The panel, shown.
	/// @param outerClip What clips it.
	/// @param depth Its depth, which picks its scratch record.
	/// @param world Where its drawing goes on screen.
	/// @return The record.
	detail::PaintRecord& scratchRecord(const Panel& panel, const Rect& outerClip, std::size_t depth,
	                                   const Affine2& world);
	/// Replays a panel's scratch record, its children drawn from scratch in between.
	/// @param panel The panel.
	/// @param record Its record.
	/// @param depth Its depth.
	/// @param world Where its drawing goes on screen.
	void scratchReplay(const Panel& panel, const detail::PaintRecord& record, std::size_t depth, const Affine2& world);
	/// Draws a child whose presentation is not idle from scratch, as replayPresented() replays it.
	/// @param parent Its parent.
	/// @param child The child.
	/// @param depth Its depth.
	/// @param parentWorld Where the parent's drawing goes on screen.
	void scratchPresented(const Panel& parent, const Panel& child, std::size_t depth, const Affine2& parentWorld);
	/// Draws a tree from scratch with its presentations, in replayPresentedTree()'s order (drawFromScratch() adds the
	/// ghosts in flight last).
	/// @param panel The tree's root.
	/// @param window What clips it: the window.
	/// @param ghosts The frame's ghosts, drawn only after the root tree; empty when the frame is not presented.
	void scratchPresentedTree(const Panel& panel, const Rect& window, std::span<const Ghost> ghosts);
	/// Draws the panels in flight met since the last call from scratch, after the rest, unclipped.
	void scratchFlights();
	/// Pushes or pops the stencil clip around a child turned or skewed by its own transform: its parent's
	/// bounds, as they are on screen. Past maxClipDepth, nothing is pushed: the child's record is clipped to the
	/// bounding box of its parent's bounds.
	/// @param parent The parent.
	/// @param child The child.
	/// @param parentWorld Where the parent's drawing goes on screen.
	/// @param step push before the child's subtree, pop after it (only if the push returned true).
	/// @return Whether a clip was added.
	bool clipChild(const Panel& parent, const Panel& child, const Affine2& parentWorld, ClipStep step);
	/// Pushes or pops a stencil clip: one white quad in a batch of its own. Past maxClipDepth, nothing is pushed.
	/// @param clip The clip, in the space of @p world.
	/// @param world Where that space goes on screen.
	/// @param step push or pop (only after a push that returned true).
	/// @return Whether a clip was added.
	bool stencilClip(const Rect& clip, const Affine2& world, ClipStep step);
	/// Replays a glass step: a batch of its own over a blurred backdrop when the frame blurs it and draws it, else
	/// its tint (opaque when transparency is reduced) in the current batch.
	/// @param record The record.
	/// @param op The step.
	void replayBackdrop(const detail::PaintRecord& record, const detail::PaintOp& op);
	/// What a glass step reaches on screen: its quads' box, and what its blur reads around it, within the window.
	/// @param record The record.
	/// @param op The step.
	/// @param world Where the record goes on screen.
	/// @return The box and the reach, in window units; nullopt when it has no quad or is outside the window.
	[[nodiscard]] std::optional<std::array<Rect, 2>> glassReach(const detail::PaintRecord& record,
	                                                            const detail::PaintOp& op, const Affine2& world) const;
	/// Replays steps of a record into the frame's batches.
	/// @param record The record.
	/// @param first Its first step to replay.
	/// @param last Past its last step to replay.
	void replay(const detail::PaintRecord& record, std::size_t first, std::size_t last);
	/// Starts the frame's first batch, on the white texture, if there is none: a colour texture or a fill goes
	/// on the current batch.
	void startBatch();
	/// Starts a text: it keeps the current atlas page if the batch draws from the same font, else page 0.
	/// @param font Its font.
	void startText(const Font& font);
	/// Replays an image step: its bitmap placed in a texture, and its quads.
	/// @param record The record.
	/// @param op The step.
	void replayImage(const detail::PaintRecord& record, const detail::PaintOp& op);
	/// Replays a GPU surface step: the surface drawn into its framebuffer if it changed, and its quads.
	/// @param record The record.
	/// @param op The step.
	void replaySurface(const detail::PaintRecord& record, const detail::PaintOp& op);
	/// Adds a step's quads to the current batch: those in the region; fills take its white texel.
	/// @param record The record.
	/// @param op The step.
	/// @param white Whether they take the white texel.
	/// @param within For an image, where it is in its texture (its quads hold coordinates within it); else nullptr.
	void addQuads(const detail::PaintRecord& record, const detail::PaintOp& op, bool white,
	              const Rect* within = nullptr);
	/// Uploads the frame's quads and draws each batch, with the shader the frame needs.
	/// @param width Window width, in window units.
	/// @param height Window height, in window units.
	/// @param shapes Whether the frame has shapes.
	/// @param color Whether the frame has colour glyphs.
	/// @param materials Whether the frame has materials: it uses the material shader.
	void submit(int width, int height, bool shapes, bool color, bool materials = false);
	/// Starts a new batch unless the current one uses the same texture.
	/// @param texture The texture.
	/// @param white Its white texel.
	void useTexture(GLuint texture, Vec2 white);
	/// Starts a new batch unless the current one draws from the same atlas page.
	/// @param font The font.
	/// @param page Its atlas page.
	void useFontPage(const Font& font, std::uint32_t page);
	/// Gives the current batch a texture for its colour quads, starting a new batch if it has another one.
	/// @param texture A font's colour page, or an image's texture.
	/// @param font The font whose colour page it is, or nullptr for an image.
	/// @param page That colour page.
	void useColorTexture(GLuint texture, const Font* font, std::uint32_t page);
	/// The texture of a font's atlas page, uploaded on first use.
	/// @param font The font.
	/// @param page The page.
	/// @param kind The page's kind.
	/// @return The texture name.
	GLuint fontTexture(const Font& font, std::uint32_t page, AtlasKind kind);
	/// Uploads the glyphs a font rasterised into an atlas page since its texture was last updated.
	///
	/// Runs after the frame's quads are collected: recording text rasterises the glyphs it meets for the first time.
	/// @param font The font.
	/// @param page The page; fontTexture() made its texture.
	/// @param kind The page's kind.
	void updateFontTexture(const Font& font, std::uint32_t page, AtlasKind kind);
	/// Draws each batch with its textures: the uploaded vertices, one draw call per batch.
	/// @param color Whether the frame's shader samples colour pages, which each batch then binds.
	/// @pre The frame's program, vertex array and vertex buffer are bound.
	void drawBatches(bool color);
	/// Gives back what a peak left vertices_ and batches_, once frames have used far less for a while
	/// (detail::ShrinkAfterPeak). Called before they are cleared for a frame.
	void shrinkAfterPeak();
	/// Grows the index buffer to address enough quads; it never shrinks.
	/// @param quads Quads in this frame.
	/// @pre The vertex array is bound.
	void reserveQuads(std::size_t quads);

	/// Uploads a square, linearly filtered texture.
	/// @param size Width and height, in texels.
	/// @param pixels Its texels, top row first: one byte of coverage each, or four of RGBA for a colour page.
	/// @param kind Which of the two.
	/// @return The texture.
	static Texture createTexture(int size, std::span<const std::uint8_t> pixels, AtlasKind kind = AtlasKind::coverage);

	/// A linked shader program, and the size its scale uniform was last set for.
	struct Shader {
		Program program;          ///< The program.
		GLint scaleLocation = -1; ///< Its uScale uniform.
		int width = -1;           ///< The width uScale was last set for.
		int height = -1;          ///< The height uScale was last set for.
	};
	/// Links the material shader the first time a frame needs it.
	/// @return It.
	/// @throws std::runtime_error If it fails to link.
	Shader& materialShader();

	/// By what a frame has: plain, shapes, colour glyphs, both, materials. A frame uses the first that draws
	/// everything it has, so frames without shapes, colour glyphs or materials keep their pixels. The fifth is linked
	/// the first time a frame has a material (materialShader()).
	std::array<Shader, 5> shaders_;
	MaterialUniforms materialUniforms_; ///< The fifth shader's uniforms.
	/// Where the framebuffer's first pixel is in the window's, for the grain: a cached subtree's texture's place.
	std::array<float, 2> pixelOrigin_{};
	Backdrop backdrop_;                                            ///< Blurs what is behind glass.
	detail::TextureLimits limits_;                                 ///< See limits().
	VertexArray vertexArray_;                                      ///< Vertex layout and index buffer binding.
	Buffer vertexBuffer_;                                          ///< Re-specified every frame (orphaning).
	Buffer indexBuffer_;                                           ///< 0 1 2, 2 3 0 per quad.
	Texture whiteTexture_;                                         ///< 1x1, for frames without text.
	std::unordered_map<std::uint64_t, FontTextures> fontTextures_; ///< By Font::id().
	detail::GeometryCache cache_;                                  ///< The panels' geometry, frame after frame.
	ImageTextures images_;                                         ///< The images drawn.
	SubtreeTextures subtrees_;                                     ///< The cached subtrees' textures.
	Surfaces surfaces_;                                            ///< The GPU surfaces drawn.

	// Per frame, reused so steady-state frames don't allocate
	std::vector<detail::Vertex> vertices_;    ///< 4 per quad.
	std::vector<Batch> batches_;              ///< In drawing order.
	detail::ShrinkAfterPeak verticesShrink_;  ///< When vertices_ gives back what a peak left it.
	detail::ShrinkAfterPeak batchesShrink_;   ///< Likewise for batches_.
	std::optional<Rect> region_;              ///< The region drawn, if not everything.
	std::uint32_t textPage_ = 0;              ///< The atlas page the text being replayed draws from.
	std::deque<detail::PaintRecord> scratch_; ///< drawFromScratch()'s records, one per depth (deque: they stay put).
	bool scratchShapes_ = false;              ///< drawFromScratch() recorded a shape.
	bool scratchColor_ = false;               ///< drawFromScratch() recorded a colour glyph.
	bool scratchMaterials_ = false;           ///< drawFromScratch() recorded a material.
	detail::GlassParts glass_;                ///< The frame's glass (findGlass()).
	std::vector<GlassJob> glassJobs_;         ///< The glass the frame blurs, as its batches meet it.
	detail::MaterialCounts materialCounts_;   ///< See materialCounts().
	Light light_{};                           ///< The frame's light.
	bool reducedTransparency_ = false;        ///< The frame's glass draws its tint, opaque.
	const Panel* replaying_ = nullptr;        ///< The panel whose record is being replayed.
	std::size_t drawCalls_ = 0;               ///< See drawCalls().
	Affine2 world_;                           ///< Where the record being replayed goes on screen.
	std::size_t clipDepth_ = 0;               ///< Stencil clips pushed while replaying.
	StencilClips stencil_;                    ///< The stencil clips, as the batches are drawn.
	float alpha_ = 1.0f;                      ///< The presentations' opacity of the subtree being replayed.
	/// The opacity the tree being drawn started at: a panel in flight takes it, and none of its parents' fades (one
	/// that enters would hide at its first frame a part that flies into it, drawn elsewhere before).
	float treeAlpha_ = 1.0f;
	Rect window_{};                             ///< The window drawFromScratch() draws, on screen: clips the flights.
	bool inFlight_ = false;                     ///< Replaying the panels in flight: nested ones are replayed in place.
	bool drewGhosts_ = false;                   ///< This frame drew a ghost: it needs the colour glyph shader.
	bool presented_ = true;                     ///< drawFromScratch() draws the presentations (detail::Frame).
	std::vector<Flight> flights_;               ///< The panels in flight met in the tree being replayed.
	std::vector<ScratchFlight> scratchFlights_; ///< Likewise, drawing from scratch.
	GLuint before_ = 0;                         ///< See setBeforePicture(); not owned.
	Vec2 beforeSize_{};                         ///< See setBeforePicture().
	/// The quads and batches of a frame set aside while a cached subtree is drawn into its texture.
	struct Pass {
		std::vector<detail::Vertex> vertices; ///< Its quads.
		std::vector<Batch> batches;           ///< Its batches.
	};
	std::deque<Pass> passes_;   ///< By depth of cached subtrees inside cached subtrees (deque: they stay put).
	std::size_t passDepth_ = 0; ///< The passes set aside now.
	int framebufferWidth_ = 0;  ///< The frame's framebuffer width, in pixels.
	int framebufferHeight_ = 0; ///< The frame's framebuffer height, in pixels.
	int frameWidth_ = 0;        ///< The frame's width, in window units.
	int frameHeight_ = 0;       ///< The frame's height, in window units.
	float pixelScale_ = 1.0f;   ///< The frame's framebuffer pixels per window unit.
	/// The paint generation of whole frames drawn by draw(root, ...), counted from the top so it never meets a
	/// window's.
	std::uint64_t ownGeneration_ = std::uint64_t{1} << 63;

	std::size_t quadCapacity_ = 0; ///< Quads the index buffer can address.
};

} // namespace affresco::gl
