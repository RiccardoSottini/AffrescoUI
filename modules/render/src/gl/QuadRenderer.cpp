/// @file
/// gl::QuadRenderer: its shader programs, the frame drawn from the retained geometry (all of it, or only a
/// damaged region), the panels' clips, and the batches of quads with their textures.

#include "gl/QuadRenderer.hpp"
#include "gl/Context.hpp"
#include "gl/QuadShaders.hpp"
#include "paint/PaintRecorder.hpp"
#include "gl/Shader.hpp"
#include "gl/surfaces/SurfaceState.hpp"

#include "affresco/render/Bitmap.hpp"
#include "affresco/render/Font.hpp"
#include "affresco/render/Panel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <numbers>
#include <string>
#include <utility>

namespace affresco::gl {

namespace {

/// Joins the parts of a shader.
/// @param parts Its parts, in order.
/// @return Its source.
std::string join(std::initializer_list<std::string_view> parts) {
	std::string source;
	for(const std::string_view part : parts) source += part;
	return source;
}

/// Links quadShaders::vertexSource with a fragment shader, each after its shaderPrelude().
/// @param fragmentParts The fragment shader's parts, in order.
/// @return The program.
Program linkQuadProgram(std::initializer_list<std::string_view> fragmentParts) {
	std::string fragmentSource(shaderPrelude(ShaderStage::fragment));
	for(const std::string_view part : fragmentParts) fragmentSource += part;
	return linkProgram(join({shaderPrelude(ShaderStage::vertex), quadShaders::vertexSource}), fragmentSource);
}

constexpr std::size_t indicesPerQuad = 6; ///< Two triangles.

/// Converts to a normalized 16-bit integer.
/// @param value In [0, 1]; clamped.
/// @return In [0, 65535].
std::uint16_t toUnorm16(float value) noexcept {
	return static_cast<std::uint16_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 65535.0f));
}

/// Whether a panel is a translucent group whose texture, made from the records of the frame before, can be
/// drawn as laid out.
/// @param opacity The panel's drawn opacity.
/// @param geometry The panel's geometry, or null.
/// @return Whether it is.
bool translucentCached(float opacity, const detail::PanelGeometry* geometry) noexcept {
	return opacity < 1.0f && geometry && geometry->recorded && geometry->cached && geometry->world.isIdentity() &&
	       !geometry->subtreeTransformed;
}

/// Whether a subtree is drawn as laid out, as a texture holds it: not moved or turned, and with no transform or
/// presentation inside.
/// @param geometry The geometry of the subtree's top.
/// @return Whether it is.
bool asLaidOut(const detail::PanelGeometry& geometry) noexcept {
	return geometry.world.isIdentity() && !geometry.subtreeTransformed && !geometry.subtreePresented;
}

/// Whether a cached group's texture fits a picture drawn from scratch: the texture holds the presentations of the
/// frame before, so it fits a picture that draws them, or a group that has none.
/// @param geometry The group's geometry.
/// @param presented Whether the picture draws the presentations.
/// @return Whether it fits.
bool textureFits(const detail::PanelGeometry& geometry, bool presented) noexcept {
	return !geometry.subtreePresented && (presented || !geometry.presented);
}

/// A parent's clip for its children, in a child's own space.
/// @param parent The parent.
/// @param child The child.
/// @return The clip, bounding the transformed one when the child is transformed.
Rect clipInChild(const Panel& parent, const Panel& child) {
	const std::optional<Affine2> inverse = child.isTransformed() ? child.localTransform().inverse() : std::nullopt;
	const Rect clip = detail::childrenClip(parent);
	return inverse ? inverse->boundingBox(clip) : clip;
}

/// The opacity a tree drawn on its own takes from the panels around it while a morph runs: an overlay is drawn
/// after the tree that holds it, so its ancestors' presentations don't reach it as they reach their other children.
/// @param panel The overlay or the tooltip; the window's root, which has none around it.
/// @return The product of their presentations' opacities; 1 when none is presented.
[[nodiscard]] float aroundAlpha(const Panel& panel) noexcept {
	float alpha = 1.0f;
	for(const Panel* around = panel.parent(); around; around = around->parent())
		if(const Presentation* shown = detail::presentationOf(*around)) alpha *= shown->alpha;
	return alpha;
}

} // namespace

QuadRenderer::QuadRenderer()
    : shaders_{
          Shader{linkQuadProgram({quadShaders::coverageFunctions, quadShaders::plainFragmentSource})},
          Shader{linkQuadProgram({quadShaders::coverageFunctions, quadShaders::shapeInputs, quadShaders::shapeFunctions,
		                          quadShaders::shapeMain})},
          Shader{linkQuadProgram({quadShaders::coverageFunctions, quadShaders::shapeInputs, quadShaders::colorFunctions,
		                          quadShaders::colorMain})},
          Shader{linkQuadProgram({quadShaders::coverageFunctions, quadShaders::shapeInputs, quadShaders::shapeFunctions,
		                          quadShaders::colorFunctions, quadShaders::shapeColorMain})}},
      limits_(queryTextureLimits()), vertexArray_(VertexArray::create()), vertexBuffer_(Buffer::create()),
      indexBuffer_(Buffer::create()) {
	images_.setLargestSide(limits_.textureSide);
	subtrees_.setLargestSide(limits_.textureSide);
	for(Shader& shader : shaders_) {
		if(!shader.program.id()) continue; // the material shader, linked on first use
		shader.scaleLocation = glGetUniformLocation(shader.program.id(), "uScale");
		glUseProgram(shader.program.id());
		glUniform1i(glGetUniformLocation(shader.program.id(), "uAtlas"), 0);
		if(const GLint colorAtlas = glGetUniformLocation(shader.program.id(), "uColorAtlas"); colorAtlas >= 0)
			glUniform1i(colorAtlas, 1);
	}

	static constexpr std::array<std::uint8_t, 1> white{255};
	whiteTexture_ = createTexture(1, white);

	// The vertex layout and the index buffer binding are stored in the VAO once, then reused every frame
	glBindVertexArray(vertexArray_.id());

	glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer_.id());
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(detail::Vertex),
	                      reinterpret_cast<const void*>(offsetof(detail::Vertex, x)));
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(1, 2, GL_UNSIGNED_SHORT, GL_TRUE, sizeof(detail::Vertex),
	                      reinterpret_cast<const void*>(offsetof(detail::Vertex, u)));
	glEnableVertexAttribArray(1);
	glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(detail::Vertex),
	                      reinterpret_cast<const void*>(offsetof(detail::Vertex, r)));
	glEnableVertexAttribArray(2);
	glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(detail::Vertex),
	                      reinterpret_cast<const void*>(offsetof(detail::Vertex, insideX)));
	glEnableVertexAttribArray(3);
	glVertexAttribPointer(4, 4, GL_UNSIGNED_SHORT, GL_FALSE, sizeof(detail::Vertex),
	                      reinterpret_cast<const void*>(offsetof(detail::Vertex, radius)));
	glEnableVertexAttribArray(4);

	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer_.id());

	glBindVertexArray(0);
}

void QuadRenderer::startFrame(const detail::Frame& frame) {
	std::array<GLint, 4> viewport{};
	glGetIntegerv(GL_VIEWPORT, viewport.data());
	framebufferWidth_ = viewport[2];
	framebufferHeight_ = viewport[3];
	frameWidth_ = frame.width;
	frameHeight_ = frame.height;
	pixelScale_ = frameWidth_ > 0 ? static_cast<float>(framebufferWidth_) / static_cast<float>(frameWidth_) : 1.0f;
	shrinkAfterPeak(); // before the last frame's use is cleared
	vertices_.clear();
	batches_.clear();
	drawCalls_ = 0;
	clipDepth_ = 0;
	alpha_ = 1.0f;
	drewGhosts_ = false;
	glassJobs_.clear();
	materialCounts_ = {};
	replaying_ = nullptr;
	std::erase_if(fontTextures_, [](const auto& entry) { return entry.second.font.expired(); });
	images_.collect();
	surfaces_.collect();
}

// The geometry holds the presentations (the live frame): this draws them, and the frame's ghosts
void QuadRenderer::draw(const detail::Frame& frame, const std::optional<Rect>& region, bool shapes, bool color,
                        bool materials) {
	startFrame(frame);
	materialCounts_.materialFallbacks = glass_.fallbacks;
	region_ = region;
	replayPresentedTree(frame.root, frame.ghosts);
	for(const Panel* overlay : frame.overlays) replayPresentedTree(*overlay, {});
	if(frame.tooltip) replayPresentedTree(*frame.tooltip, {});
	if(!frame.ghosts.empty()) addGhosts(frame.ghosts, true); // the before picture is the whole window as it was
	if(!region_) subtrees_.collect(); // a region's frame may have skipped cached subtrees that are still there
	region_.reset();
	submit(frame.width, frame.height, shapes, color || drewGhosts_, materials);
}

void QuadRenderer::findGlass(const detail::Frame& frame, bool canvas, bool glass) {
	light_ = frame.light;
	reducedTransparency_ = frame.reducedTransparency;
	if(glass) detail::findGlass(frame, canvas && !frame.reducedTransparency, glass_);
	else glass_ = {};
}

// Each blurred panel's first glass step, as the frame replays it: its record where its geometry puts it
std::vector<Rect> QuadRenderer::glassReaches(const detail::Frame& frame) const {
	std::vector<Rect> reaches;
	const Rect window{0.0f, 0.0f, static_cast<float>(frame.width), static_cast<float>(frame.height)};
	for(const Panel* panel : glass_.blurred) {
		const detail::PanelGeometry* geometry = panel->geometry_.get();
		if(!geometry || !geometry->recorded) continue;
		const detail::PaintRecord& record = geometry->record;
		const auto op = std::ranges::find_if(record.ops, [](const detail::PaintOp& step) {
			return step.step == detail::PaintStep::backdrop && step.page == 0;
		});
		if(op == record.ops.end() || op->quads == 0) continue;
		const Rect box = detail::boundsOf(
		    std::span(record.vertices)
		        .subspan(op->firstQuad * detail::verticesPerQuad, op->quads * detail::verticesPerQuad));
		const Rect onScreen = geometry->world.isIdentity() ? box : geometry->world.boundingBox(box);
		const float spread = record.glass.front().blur * 1.5f; // three standard deviations of blur / 2
		const Rect reach = detail::intersect(
		    {onScreen.left - spread, onScreen.top - spread, onScreen.right + spread, onScreen.bottom + spread}, window);
		if(reach.right > reach.left && reach.bottom > reach.top) reaches.push_back(reach);
	}
	return reaches;
}

void QuadRenderer::drawFromScratch(const detail::Frame& frame) {
	startFrame(frame);
	scratchShapes_ = scratchColor_ = scratchMaterials_ = false;
	findGlass(frame, true, true);
	materialCounts_.materialFallbacks = glass_.fallbacks;
	presented_ = frame.presented;
	const Rect window{0.0f, 0.0f, static_cast<float>(frame.width), static_cast<float>(frame.height)};
	scratchPresentedTree(frame.root, window, frame.presented ? frame.ghosts : std::span<const Ghost>{});
	for(const Panel* overlay : frame.overlays) scratchPresentedTree(*overlay, window, {});
	if(frame.tooltip) scratchPresentedTree(*frame.tooltip, window, {});
	if(frame.presented && !frame.ghosts.empty()) addGhosts(frame.ghosts, true);
	presented_ = true;
	submit(frame.width, frame.height, scratchShapes_, scratchColor_ || drewGhosts_, scratchMaterials_);
}

void QuadRenderer::draw(Panel& root, std::span<Panel* const> overlays, Panel* tooltip, int width, int height) {
	// A generation of its own, so every panel is recorded again: this renderer may not be the window's
	const detail::Frame frame{root, overlays, tooltip, width, height, 0, ++ownGeneration_, std::nullopt, true};
	std::array<GLint, 4> viewport{}; // the framebuffer's pixels: what the text is rasterised for
	glGetIntegerv(GL_VIEWPORT, viewport.data());
	const detail::Refreshed refreshed =
	    refresh(frame, width > 0 ? static_cast<float>(viewport[2]) / static_cast<float>(width) : 1.0f);
	findGlass(frame, true, refreshed.glass);
	draw(frame, std::nullopt, refreshed.shapes, refreshed.color, refreshed.materials);
}

// One program for the whole frame, so shapes and colour glyphs still never break a batch
void QuadRenderer::submit(int width, int height, bool shapes, bool color, bool materials) {
	const std::size_t quads = vertices_.size() / detail::verticesPerQuad;
	if(quads == 0) return;

	Shader& shader = materials ? materialShader() : shaders_[(shapes ? 1u : 0u) + (color ? 2u : 0u)];
	glUseProgram(shader.program.id());
	if(materials) { // towards the light on screen, y down, scaled by how low it stands; its warmth
		constexpr float radians = std::numbers::pi_v<float> / 180.0f;
		const float across = std::cos(light_.height * radians);
		glUniform4f(materialUniforms_.light, std::sin(light_.angle * radians) * across,
		            -std::cos(light_.angle * radians) * across, 0.0f, light_.warmth);
		glUniform2fv(materialUniforms_.pixelOrigin, 1, pixelOrigin_.data());
		// Something on the backdrop's unit until a glass batch binds what it blurred: a sampler on no texture is
		// refused by some drivers, even unread
		glActiveTexture(GL_TEXTURE2);
		glBindTexture(GL_TEXTURE_2D, whiteTexture_.id());
		glActiveTexture(GL_TEXTURE0);
	}
	if(width != shader.width || height != shader.height) {
		glUniform2f(shader.scaleLocation, 2.0f / static_cast<float>(width), -2.0f / static_cast<float>(height));
		shader.width = width;
		shader.height = height;
	}

	bool clips = false;
	for(const Batch& batch : batches_) {
		if(batch.font) updateFontTexture(*batch.font, batch.page, AtlasKind::coverage);
		if(batch.colorFont) updateFontTexture(*batch.colorFont, batch.colorPage, AtlasKind::color);
		clips = clips || batch.clip != ClipStep::none;
	}

	glBindVertexArray(vertexArray_.id());
	reserveQuads(quads);

	// Re-specifying the whole store lets the driver orphan the old one instead of waiting for the GPU to finish with it
	glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer_.id());
	glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices_.size() * sizeof(detail::Vertex)), vertices_.data(),
	             GL_STREAM_DRAW);

	if(clips) stencil_.start();
	drawBatches(color || materials);
	if(clips) stencil_.finish();
	glBindVertexArray(0);
}

void QuadRenderer::drawBatches(bool color) {
	glActiveTexture(GL_TEXTURE0);
	for(const Batch& batch : batches_) {
		if(batch.quadCount == 0) continue;
		// Glass: what the batches before drew behind it, blurred, before its own textures are bound (the blur binds
		// its passes' on unit 0)
		if(batch.backdrop != 0) {
			const GlassJob& job = glassJobs_[batch.backdrop - 1];
			const Backdrop::Blurred blurred = backdrop_.blur(job.area, job.sigma, job.factor);
			glUniform4fv(materialUniforms_.backdropArea, 1, blurred.area.data());
			glUniform4fv(materialUniforms_.backdropLimit, 1, blurred.limit.data());
			glUniform4f(materialUniforms_.glass, job.saturation, job.refraction, pixelScale_, 0.0f);
			++materialCounts_.backdropPasses;
			materialCounts_.backdropPixels +=
			    static_cast<std::size_t>(job.area.width) * static_cast<std::size_t>(job.area.height);
		}
		if(color) {
			glActiveTexture(GL_TEXTURE1);
			glBindTexture(GL_TEXTURE_2D, batch.colorTexture != 0 ? batch.colorTexture : whiteTexture_.id());
			glActiveTexture(GL_TEXTURE0);
		}
		glBindTexture(GL_TEXTURE_2D, batch.texture);
		if(batch.clip != ClipStep::none) stencil_.beginStep(batch.clip);
		glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(batch.quadCount * indicesPerQuad), GL_UNSIGNED_INT,
		               reinterpret_cast<const void*>(batch.firstQuad * indicesPerQuad * sizeof(GLuint)));
		if(batch.clip != ClipStep::none) stencil_.endStep(batch.clip);
		++drawCalls_;
	}
}

// Pre-order traversal: parents first, so children (and later siblings) are drawn on top. A subtree outside the region
// draws nothing there: its children are clipped to its bounds, and its shadow is in its record's extent
void QuadRenderer::replayTree(const Panel& panel) {
	if(!panel.isShown()) return; // hidden panels hide their whole subtree
	const detail::PanelGeometry* geometry = panel.geometry_.get();
	if(!geometry || !geometry->recorded) return;
	// A subtree with presentations may draw outside its reach (its panels in flight)
	if(region_ && !panel.overflows() && !geometry->subtreePresented &&
	   !detail::overlaps(*region_, detail::screenReachOf(*geometry)))
		return;
	// A texture holds a subtree as laid out: any other is drawn directly
	if(geometry->cached && asLaidOut(*geometry) && replayCached(panel, *geometry)) return;
	replayContent(panel, geometry->record);
}

void QuadRenderer::replayContent(const Panel& panel, const detail::PaintRecord& record) {
	const Affine2 world = panel.geometry_->world;
	world_ = world;
	replaying_ = &panel;
	replay(record, 0, record.overStart);
	for(const auto& child : panel.children()) {
		if(child->isOverlay()) continue; // overlays are drawn after the whole tree
		if(const detail::PanelGeometry* below = child->geometry_.get(); below && below->presented) {
			replayPresented(panel, *child, world);
			continue;
		}
		const bool clipped = clipChild(panel, *child, world, ClipStep::push);
		replayTree(*child);
		if(clipped) clipChild(panel, *child, world, ClipStep::pop);
	}
	world_ = world;
	replaying_ = &panel;
	replay(record, record.overStart, record.ops.size());
}

// A tree's top has no parent to clip it or to set it aside: only its opacity applies (an overlay's, times its
// ancestors': see aroundAlpha())
void QuadRenderer::replayPresentedTree(const Panel& panel, std::span<const Ghost> ghosts) {
	const detail::PanelGeometry* geometry = panel.geometry_.get();
	alpha_ = (geometry && geometry->presented ? geometry->alpha : 1.0f) * aroundAlpha(panel);
	treeAlpha_ = alpha_;
	replayTree(panel);
	alpha_ = 1.0f;
	if(!ghosts.empty()) addGhosts(ghosts, false);
	if(!flights_.empty()) replayFlights();
}

void QuadRenderer::replayPresented(const Panel& parent, const Panel& child, const Affine2& parentWorld) {
	const detail::PanelGeometry& geometry = *child.geometry_;
	if(!child.isShown() || !geometry.recorded) return;
	if(geometry.flight && !inFlight_) {
		flights_.push_back({&child, treeAlpha_});
		return;
	}
	const Rect clip = detail::childrenClip(parent);
	const bool clipped = !geometry.flight &&
	                     needsClip(parent, child, geometry.offset, detail::screenReachOf(geometry), parentWorld) &&
	                     stencilClip(clip, parentWorld, ClipStep::push);
	const float alpha = std::exchange(alpha_, alpha_ * geometry.alpha);
	replayTree(child);
	alpha_ = alpha;
	if(clipped) stencilClip(clip, parentWorld, ClipStep::pop);
}

// A panel in flight inside another is replayed in place, so none is added while this runs
void QuadRenderer::replayFlights() {
	inFlight_ = true;
	for(const Flight& flight : flights_) {
		alpha_ = flight.alpha * flight.panel->geometry_->alpha;
		replayTree(*flight.panel);
	}
	flights_.clear();
	alpha_ = 1.0f;
	inFlight_ = false;
}

// One quad each, of the before picture (opaque, so the colour glyph shader takes its texels as they are); its
// bottom row is v = 0
void QuadRenderer::addGhosts(std::span<const Ghost> ghosts, bool flight) {
	if(before_ == 0 || beforeSize_.x <= 0.0f || beforeSize_.y <= 0.0f) return;
	for(const Ghost& ghost : ghosts) {
		if(ghost.flight != flight || (region_ && !detail::overlaps(*region_, ghost.at))) continue;
		startBatch();
		useColorTexture(before_, nullptr, 0);
		const auto alpha = static_cast<std::uint8_t>(std::lround(std::clamp(ghost.alpha, 0.0f, 1.0f) * 255.0f));
		const auto corner = [this, alpha](float x, float y, float fromX, float fromY) {
			return detail::Vertex{x,
			                      y,
			                      toUnorm16(fromX / beforeSize_.x),
			                      toUnorm16(1.0f - fromY / beforeSize_.y),
			                      255,
			                      255,
			                      255,
			                      alpha,
			                      0.0f,
			                      0.0f,
			                      0,
			                      0,
			                      0,
			                      static_cast<std::uint16_t>(detail::QuadKind::colorGlyph)};
		};
		const Rect& at = ghost.at;
		const Rect& from = ghost.from;
		vertices_.push_back(corner(at.left, at.top, from.left, from.top));
		vertices_.push_back(corner(at.right, at.top, from.right, from.top));
		vertices_.push_back(corner(at.right, at.bottom, from.right, from.bottom));
		vertices_.push_back(corner(at.left, at.bottom, from.left, from.bottom));
		++batches_.back().quadCount;
		drewGhosts_ = true;
	}
}

// The child's record was clipped as laid out: moved, only its parent's clip on screen still holds it
bool QuadRenderer::needsClip(const Panel& parent, const Panel& child, Vec2 offset, const Rect& reach,
                             const Affine2& parentWorld) noexcept {
	if(!child.localTransform().isAxisAligned()) return true;
	if(offset.x == 0.0f && offset.y == 0.0f) return false;
	if(child.overflows() || !parentWorld.isAxisAligned()) return true;
	return !detail::inside(reach, parentWorld.boundingBox(detail::childrenClip(parent)));
}

void QuadRenderer::scratchTree(const Panel& panel, const Rect& outerClip, std::size_t depth, const Affine2& parentWorld,
                               const Panel* parent) {
	if(!panel.isShown()) return;
	// A translucent group (Panel::drawnOpacity()) is drawn as a full frame draws it, through its texture: drawn
	// directly its parts would blend one by one. Its texture is made from the records of the frame drawn before,
	// which hold the presentations: a group whose presentations the frame leaves out is drawn directly
	const detail::PanelGeometry* geometry = panel.geometry_.get();
	if(translucentCached(panel.drawnOpacity(), geometry) && textureFits(*geometry, presented_) &&
	   replayCached(panel, *geometry)) {
		scratchColor_ = true;
		return;
	}
	const Presentation* shown = presented_ ? detail::presentationOf(panel) : nullptr;
	const Affine2 world = detail::worldOf(panel, parentWorld, shown);
	const detail::PaintRecord& record = scratchRecord(panel, outerClip, depth, world);
	// Clipped as replayPresented() clips it, on what it reaches
	const Vec2 offset = shown ? Vec2{shown->dx, shown->dy} : Vec2{};
	const Rect reach = detail::reachOf(panel.bounds(), record);
	const bool clipped =
	    parent &&
	    needsClip(*parent, panel, offset, world.isIdentity() ? reach : world.boundingBox(reach), parentWorld) &&
	    stencilClip(detail::childrenClip(*parent), parentWorld, ClipStep::push);
	scratchReplay(panel, record, depth, world);
	if(clipped) stencilClip(detail::childrenClip(*parent), parentWorld, ClipStep::pop);
}

detail::PaintRecord& QuadRenderer::scratchRecord(const Panel& panel, const Rect& outerClip, std::size_t depth,
                                                 const Affine2& world) {
	if(scratch_.size() <= depth) scratch_.emplace_back();
	detail::PaintRecord& record = scratch_[depth];
	record.clear();
	const Presentation* shown = presented_ ? detail::presentationOf(panel) : nullptr;
	const std::optional<detail::PaintLook> look = shown ? detail::lookOf(*shown) : std::nullopt;
	detail::PaintRecorder recorder(record, panel.bounds(), outerClip, Font::rasterScaleFor(pixelScale_),
	                               look ? &*look : nullptr);
	if(!world.isAxisAligned()) recorder.smoothEdges(panel.frame());
	panel.paint(recorder);
	record.overStart = record.ops.size();
	panel.paintOver(recorder);
	scratchShapes_ = scratchShapes_ || record.shapes;
	scratchColor_ = scratchColor_ || record.color;
	scratchMaterials_ = scratchMaterials_ || record.materials;
	return record;
}

void QuadRenderer::scratchReplay(const Panel& panel, const detail::PaintRecord& record, std::size_t depth,
                                 const Affine2& world) {
	world_ = world;
	replaying_ = &panel;
	replay(record, 0, record.overStart);
	for(const auto& child : panel.children()) {
		if(child->isOverlay()) continue;
		if(presented_ && detail::presentationOf(*child)) {
			scratchPresented(panel, *child, depth + 1, world);
			continue;
		}
		const bool clipped = clipChild(panel, *child, world, ClipStep::push);
		scratchTree(*child, clipInChild(panel, *child), depth + 1, world);
		if(clipped) clipChild(panel, *child, world, ClipStep::pop);
	}
	world_ = world;
	replaying_ = &panel;
	replay(record, record.overStart, record.ops.size());
}

void QuadRenderer::scratchPresented(const Panel& parent, const Panel& child, std::size_t depth,
                                    const Affine2& parentWorld) {
	if(!child.isShown()) return;
	const Presentation& shown = *detail::presentationOf(child);
	if(shown.flight && !inFlight_) {
		scratchFlights_.push_back(
		    {&child, detail::outerClipOf(parent, child, window_, parentWorld), depth, parentWorld, treeAlpha_});
		return;
	}
	const float alpha = std::exchange(alpha_, alpha_ * shown.alpha);
	scratchTree(child, detail::outerClipOf(parent, child, window_, parentWorld), depth, parentWorld,
	            shown.flight ? nullptr : &parent);
	alpha_ = alpha;
}

void QuadRenderer::scratchPresentedTree(const Panel& panel, const Rect& window, std::span<const Ghost> ghosts) {
	const Presentation* shown = presented_ ? detail::presentationOf(panel) : nullptr;
	alpha_ = (shown ? shown->alpha : 1.0f) * (presented_ ? aroundAlpha(panel) : 1.0f);
	treeAlpha_ = alpha_;
	window_ = window;
	scratchTree(panel, window, 0, {});
	alpha_ = 1.0f;
	if(!ghosts.empty()) addGhosts(ghosts, false);
	if(!scratchFlights_.empty()) scratchFlights();
}

void QuadRenderer::scratchFlights() {
	inFlight_ = true;
	for(const ScratchFlight& flight : scratchFlights_) { // none is added while this runs, as replayFlights()
		alpha_ = flight.alpha * detail::presentationOf(*flight.panel)->alpha;
		scratchTree(*flight.panel, flight.outerClip, flight.depth, flight.parentWorld);
	}
	scratchFlights_.clear();
	alpha_ = 1.0f;
	inFlight_ = false;
}

bool QuadRenderer::clipChild(const Panel& parent, const Panel& child, const Affine2& parentWorld, ClipStep step) {
	if(!child.isShown() || child.localTransform().isAxisAligned()) return false;
	return stencilClip(parent.childClip(), parentWorld, step);
}

// The clip is one white quad in a batch of its own, then the batch in use carries on in a new one
bool QuadRenderer::stencilClip(const Rect& clip, const Affine2& world, ClipStep step) {
	if(step == ClipStep::push && clipDepth_ >= maxClipDepth) return false;
	if(batches_.empty()) useTexture(whiteTexture_.id(), {0.5f, 0.5f});
	Batch resume = batches_.back();
	const std::size_t first = vertices_.size() / detail::verticesPerQuad;
	batches_.push_back({whiteTexture_.id(), {0.5f, 0.5f}, first, 1});
	batches_.back().clip = step;
	const std::uint16_t half = toUnorm16(0.5f);
	for(const Vec2 corner : {Vec2{clip.left, clip.top}, Vec2{clip.right, clip.top}, Vec2{clip.right, clip.bottom},
	                         Vec2{clip.left, clip.bottom}}) {
		const Vec2 at = world.apply(corner);
		vertices_.push_back({at.x, at.y, half, half, 255, 255, 255, 255, 0.0f, 0.0f, 0, 0, 0, 0});
	}
	resume.firstQuad = first + 1;
	resume.quadCount = 0;
	batches_.push_back(resume);
	clipDepth_ = step == ClipStep::push ? clipDepth_ + 1 : clipDepth_ - 1;
	return true;
}

// The steps change the batches as drawing directly did: fills take the white texel of the texture in use, and text
// carries on with its font's page in use
void QuadRenderer::replay(const detail::PaintRecord& record, std::size_t first, std::size_t last) {
	using detail::PaintStep;
	for(std::size_t i = first; i < last; ++i) {
		const detail::PaintOp& op = record.ops[i];
		switch(op.step) {
		case PaintStep::fill:
			startBatch();
			addQuads(record, op, true);
			break;
		case PaintStep::text:
			startText(*op.font);
			break;
		case PaintStep::glyphs:
			if(op.page != textPage_) useFontPage(*op.font, textPage_ = op.page);
			addQuads(record, op, false);
			break;
		case PaintStep::colorGlyph:
			useColorTexture(fontTexture(*op.font, op.page, AtlasKind::color), op.font, op.page);
			addQuads(record, op, false);
			break;
		case PaintStep::image:
			replayImage(record, op);
			break;
		case PaintStep::surface:
			replaySurface(record, op);
			break;
		case PaintStep::material: // its texture coordinates are its place in its rectangle
			startBatch();
			addQuads(record, op, false);
			break;
		case PaintStep::backdrop:
			replayBackdrop(record, op);
			break;
		}
	}
}
std::optional<std::array<Rect, 2>> QuadRenderer::glassReach(const detail::PaintRecord& record,
                                                            const detail::PaintOp& op, const Affine2& world) const {
	if(op.quads == 0) return std::nullopt;
	const Rect box = detail::boundsOf(
	    std::span(record.vertices).subspan(op.firstQuad * detail::verticesPerQuad, op.quads * detail::verticesPerQuad));
	const Rect onScreen = world.isIdentity() ? box : world.boundingBox(box);
	const float spread = record.glass[op.page].blur * 1.5f; // three standard deviations of blur / 2
	const Rect window{0.0f, 0.0f, static_cast<float>(frameWidth_), static_cast<float>(frameHeight_)};
	const Rect reach = detail::intersect(
	    {onScreen.left - spread, onScreen.top - spread, onScreen.right + spread, onScreen.bottom + spread}, window);
	if(reach.right <= reach.left || reach.bottom <= reach.top) return std::nullopt;
	return std::array<Rect, 2>{onScreen, reach};
}

// A blurred glass part is a batch of its own, between copies of the batch it interrupts (as a stencil clip is), so the
// batches before it are drawn when its backdrop is copied. Outside the region it is left out, as any quad is, and
// breaks no batch: the frame draws the same batches as without it
void QuadRenderer::replayBackdrop(const detail::PaintRecord& record, const detail::PaintOp& op) {
	startBatch();
	if(op.page == 0 && replaying_ && glass_.blurs(*replaying_)) {
		if(const auto reach = glassReach(record, op, world_);
		   reach && (!region_ || detail::overlaps(*region_, (*reach)[1]))) {
			const detail::GlassStep& glass = record.glass[op.page];
			const float scaleX = static_cast<float>(framebufferWidth_) / static_cast<float>(std::max(frameWidth_, 1));
			const float scaleY = static_cast<float>(framebufferHeight_) / static_cast<float>(std::max(frameHeight_, 1));
			const Rect& area = (*reach)[1];
			const int left = std::max(static_cast<int>(std::floor(area.left * scaleX)), 0);
			const int right = std::min(static_cast<int>(std::ceil(area.right * scaleX)), framebufferWidth_);
			const int top = std::max(static_cast<int>(std::floor(area.top * scaleY)), 0);
			const int bottom = std::min(static_cast<int>(std::ceil(area.bottom * scaleY)), framebufferHeight_);
			if(right > left && bottom > top) {
				glassJobs_.push_back({{left, framebufferHeight_ - bottom, right - left, bottom - top},
				                      glass.blur * 0.5f * scaleX,
				                      glass.blur > 16.0f ? 4 : 2,
				                      glass.saturation,
				                      glass.refraction});
				Batch resume = batches_.back();
				const std::size_t first = vertices_.size() / detail::verticesPerQuad;
				batches_.push_back(resume);
				batches_.back().firstQuad = first;
				batches_.back().quadCount = 0;
				batches_.back().backdrop = glassJobs_.size();
				addQuads(record, op, false);
				resume.firstQuad = vertices_.size() / detail::verticesPerQuad;
				resume.quadCount = 0;
				batches_.push_back(resume);
				return;
			}
		}
	}
	// Its tint: the vertices' kind and opacity as QuadKind::material says
	const std::size_t first = vertices_.size();
	addQuads(record, op, false);
	const auto tint = detail::materialQuadKind(MaterialKind::None);
	for(detail::Vertex& vertex : std::span(vertices_).subspan(first)) {
		vertex.kind = tint;
		if(reducedTransparency_) vertex.u = 65535;
	}
}

QuadRenderer::Shader& QuadRenderer::materialShader() {
	Shader& shader = shaders_[4];
	if(shader.program.id()) return shader;
	shader.program =
	    linkQuadProgram({quadShaders::coverageFunctions, quadShaders::shapeInputs, quadShaders::shapeFunctions,
		                 quadShaders::colorFunctions, quadShaders::materialFunctions, quadShaders::materialMain});
	const GLuint program = shader.program.id();
	shader.scaleLocation = glGetUniformLocation(program, "uScale");
	glUseProgram(program);
	glUniform1i(glGetUniformLocation(program, "uAtlas"), 0);
	glUniform1i(glGetUniformLocation(program, "uColorAtlas"), 1);
	glUniform1i(glGetUniformLocation(program, "uBackdrop"), 2);
	materialUniforms_ = {glGetUniformLocation(program, "uBackdropArea"),
	                     glGetUniformLocation(program, "uBackdropLimit"), glGetUniformLocation(program, "uGlass"),
	                     glGetUniformLocation(program, "uLight"), glGetUniformLocation(program, "uPixelOrigin")};
	return shader;
}

void QuadRenderer::startBatch() {
	if(batches_.empty()) useTexture(whiteTexture_.id(), {0.5f, 0.5f});
}
void QuadRenderer::startText(const Font& font) {
	const bool sameFont = !batches_.empty() && batches_.back().font == &font;
	textPage_ = sameFont ? batches_.back().page : 0;
	useFontPage(font, textPage_);
}
void QuadRenderer::replayImage(const detail::PaintRecord& record, const detail::PaintOp& op) {
	const ImageTextures::Placement placed = images_.place(*op.bitmap);
	if(placed.texture == 0) return; // larger than the driver allows: not drawn, as a surface that failed
	startBatch();
	useColorTexture(placed.texture, nullptr, 0);
	addQuads(record, op, false, &placed.uv);
}
// Drawn into its framebuffer first if it changed; nothing if it failed
void QuadRenderer::replaySurface(const detail::PaintRecord& record, const detail::PaintOp& op) {
	// At this frame's pixels per unit, which a picture at another scale doesn't share with the display
	op.surface->state()->scale = pixelScale_;
	const GLuint texture = surfaces_.place(op.surface->state());
	if(texture == 0) return;
	startBatch();
	useColorTexture(texture, nullptr, 0);
	addQuads(record, op, false);
}

// An image's quads hold coordinates within the image; its place in its texture is known only now
void QuadRenderer::addQuads(const detail::PaintRecord& record, const detail::PaintOp& op, bool white,
                            const Rect* within) {
	const Vec2 texel = batches_.back().white;
	const std::uint16_t u = toUnorm16(texel.x), v = toUnorm16(texel.y);
	const bool transformed = !world_.isIdentity();
	const bool faded = alpha_ < 1.0f; // a presentation's opacity
	std::array<detail::Vertex, detail::verticesPerQuad> placed{};
	for(std::uint32_t quad = op.firstQuad; quad < op.firstQuad + op.quads; ++quad) {
		auto corners = std::span(record.vertices).subspan(quad * detail::verticesPerQuad, detail::verticesPerQuad);
		if(transformed) { // the shapes' distances stay in the panel's units: the shader measures them per pixel
			std::ranges::copy(corners, placed.begin());
			for(detail::Vertex& vertex : placed) {
				const Vec2 at = world_.apply({vertex.x, vertex.y});
				vertex.x = at.x;
				vertex.y = at.y;
			}
			corners = placed;
		}
		if(region_ && !detail::overlaps(*region_, detail::boundsOf(corners))) continue;
		for(detail::Vertex vertex : corners) {
			if(white) {
				vertex.u = u;
				vertex.v = v;
			} else if(within) {
				vertex.u = toUnorm16(within->left + within->width() * static_cast<float>(vertex.u) / 65535.0f);
				vertex.v = toUnorm16(within->top + within->height() * static_cast<float>(vertex.v) / 65535.0f);
			}
			if(faded) vertex.a = static_cast<std::uint8_t>(std::lround(static_cast<float>(vertex.a) * alpha_));
			vertices_.push_back(vertex);
		}
		++batches_.back().quadCount;
	}
}

void QuadRenderer::useFontPage(const Font& font, std::uint32_t page) {
	useTexture(fontTexture(font, page, AtlasKind::coverage), font.whiteTexel(page));
	batches_.back().font = &font;
	batches_.back().page = page;
}

void QuadRenderer::useColorTexture(GLuint texture, const Font* font, std::uint32_t page) {
	if(batches_.back().colorTexture == texture) return;
	if(batches_.back().colorTexture != 0) { // another colour texture: the same coverage page, in a new batch
		const Batch current = batches_.back();
		batches_.push_back({current.texture, current.white, vertices_.size() / detail::verticesPerQuad, 0, current.font,
		                    current.page});
	}
	batches_.back().colorTexture = texture;
	batches_.back().colorFont = font;
	batches_.back().colorPage = page;
}

void QuadRenderer::useTexture(GLuint texture, Vec2 white) {
	if(!batches_.empty() && batches_.back().texture == texture) return;
	batches_.push_back({texture, white, vertices_.size() / detail::verticesPerQuad, 0});
}

GLuint QuadRenderer::fontTexture(const Font& font, std::uint32_t page, AtlasKind kind) {
	FontTextures& textures = fontTextures_[font.id()];
	if(textures.font.expired()) textures.font = font.weak_from_this();
	std::vector<PageTexture>& pages = textures.pages[static_cast<std::size_t>(kind)];
	while(pages.size() <= page) {
		const std::size_t next = pages.size();
		pages.push_back({createTexture(font.atlasSize(next, kind), font.atlasPixels(next, kind), kind),
		                 font.atlasVersion(next, kind)});
	}
	return pages[page].texture.id();
}

void QuadRenderer::updateFontTexture(const Font& font, std::uint32_t page, AtlasKind kind) {
	PageTexture& texture = fontTextures_.at(font.id()).pages[static_cast<std::size_t>(kind)][page];
	const std::uint64_t version = font.atlasVersion(page, kind);
	if(texture.version == version) return;

	const Font::AtlasRegion changed = font.atlasChangesSince(page, texture.version, kind);
	texture.version = version;
	if(changed.empty()) return;

	// Only the rectangle holding the new glyphs, read out of the whole page's rows
	const int size = font.atlasSize(page, kind);
	const std::size_t texelBytes = kind == AtlasKind::color ? 4 : 1;
	const std::size_t firstTexel =
	    static_cast<std::size_t>(changed.top) * static_cast<std::size_t>(size) + static_cast<std::size_t>(changed.left);
	glBindTexture(GL_TEXTURE_2D, texture.texture.id());
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glPixelStorei(GL_UNPACK_ROW_LENGTH, size);
	glTexSubImage2D(GL_TEXTURE_2D, 0, changed.left, changed.top, changed.right - changed.left,
	                changed.bottom - changed.top, kind == AtlasKind::color ? GL_RGBA : GL_RED, GL_UNSIGNED_BYTE,
	                font.atlasPixels(page, kind).data() + firstTexel * texelBytes);
	glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
}

Texture QuadRenderer::createTexture(int size, std::span<const std::uint8_t> pixels, AtlasKind kind) {
	Texture texture = Texture::create();
	glBindTexture(GL_TEXTURE_2D, texture.id());
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	if(kind == AtlasKind::color)
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
	else glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, size, size, 0, GL_RED, GL_UNSIGNED_BYTE, pixels.data());
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	return texture;
}

// After a peak (a long list scrolled through at once), frames that draw far less give the memory back
void QuadRenderer::shrinkAfterPeak() {
	if(const auto keep = verticesShrink_.note(vertices_.size(), vertices_.capacity()))
		detail::emptyWithCapacity(vertices_, *keep);
	if(const auto keep = batchesShrink_.note(batches_.size(), batches_.capacity()))
		detail::emptyWithCapacity(batches_, *keep);
}

// The index pattern never changes (0 1 2, 2 3 0 per quad), so it is generated only when the batch outgrows it
void QuadRenderer::reserveQuads(std::size_t quads) {
	if(quads <= quadCapacity_) return;

	quadCapacity_ = std::max<std::size_t>({quads, quadCapacity_ * 2, 64});

	std::vector<GLuint> indices;
	indices.reserve(quadCapacity_ * indicesPerQuad);
	for(std::size_t q = 0; q < quadCapacity_; ++q) {
		const auto v = static_cast<GLuint>(q * detail::verticesPerQuad);
		indices.insert(indices.end(), {v, v + 1, v + 2, v + 2, v + 3, v});
	}

	// GL_ELEMENT_ARRAY_BUFFER is VAO state: the caller has the VAO bound
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(GLuint)), indices.data(),
	             GL_STATIC_DRAW);
}

} // namespace affresco::gl
