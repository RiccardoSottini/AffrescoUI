/// @file
/// gl::OpenGlRenderer: draws a window's frames with OpenGL 4.1 core, through a gl::QuadRenderer, into canvases
/// that keep what was drawn, so a frame draws only where something changed.

#include "gl/OpenGlRenderer.hpp"
#include "gl/Context.hpp"
#include "gl/QuadRenderer.hpp"

#include "affresco/core/Log.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace affresco::gl {

namespace {

/// A frame drawn only where it changed gives way to a full frame when the change covers more of the window
/// than this: drawing everything then costs about the same, and needs no culling.
constexpr float fullFrameShare = 0.6f;

/// The pixels a region of the window covers, rounded out and a pixel wider on each side, so every pixel a quad
/// touching the region could change is in it.
/// @param region The region, in window units.
/// @param frame The frame (its size, in window units).
/// @param size The framebuffer's size.
/// @return The pixels, counted from the bottom as OpenGL does, within the framebuffer.
PixelRect pixelsOf(const Rect& region, const detail::Frame& frame, platform::PixelSize size) {
	const float scaleX = static_cast<float>(size.width) / static_cast<float>(std::max(frame.width, 1));
	const float scaleY = static_cast<float>(size.height) / static_cast<float>(std::max(frame.height, 1));
	const int left = std::max(static_cast<int>(std::floor(region.left * scaleX)) - 1, 0);
	const int right = std::min(static_cast<int>(std::ceil(region.right * scaleX)) + 1, size.width);
	const int top = std::max(static_cast<int>(std::floor(region.top * scaleY)) - 1, 0);
	const int bottom = std::min(static_cast<int>(std::ceil(region.bottom * scaleY)) + 1, size.height);
	return {left, size.height - bottom, std::max(right - left, 0), std::max(bottom - top, 0)};
}

/// Whether two sets of pixels share one.
/// @param a The first.
/// @param b The second.
/// @return Whether they overlap.
bool overlaps(const PixelRect& a, const PixelRect& b) noexcept {
	return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
}

/// Whether some pixels hold others.
/// @param outer The pixels that may hold.
/// @param inner The pixels that may be held.
/// @return Whether every one of inner is in outer.
bool holds(const PixelRect& outer, const PixelRect& inner) noexcept {
	return inner.x >= outer.x && inner.y >= outer.y && inner.x + inner.width <= outer.x + outer.width &&
	       inner.y + inner.height <= outer.y + outer.height;
}

/// The smallest set of pixels holding two.
/// @param a The first.
/// @param b The second.
/// @return Both.
PixelRect unite(const PixelRect& a, const PixelRect& b) noexcept {
	const int left = std::min(a.x, b.x), bottom = std::min(a.y, b.y);
	const int right = std::max(a.x + a.width, b.x + b.width), top = std::max(a.y + a.height, b.y + b.height);
	return {left, bottom, right - left, top - bottom};
}

/// The region of the window some pixels cover: what a frame drawn in them must replay.
/// @param pixels The pixels.
/// @param frame The frame.
/// @param size The framebuffer's size.
/// @return The region, in window units.
Rect regionOf(const PixelRect& pixels, const detail::Frame& frame, platform::PixelSize size) {
	const float unitsX = static_cast<float>(frame.width) / static_cast<float>(std::max(size.width, 1));
	const float unitsY = static_cast<float>(frame.height) / static_cast<float>(std::max(size.height, 1));
	const int top = size.height - pixels.y - pixels.height;
	return {static_cast<float>(pixels.x) * unitsX, static_cast<float>(top) * unitsY,
	        static_cast<float>(pixels.x + pixels.width) * unitsX, static_cast<float>(top + pixels.height) * unitsY};
}

/// The OpenGL renderer: a QuadRenderer for the panels, and canvases for the window and for screenshots.
class OpenGlRenderer final : public detail::Renderer {
public:
	void draw(const detail::Frame& frame, platform::PixelSize size) override {
		if(render(screen_, frame, size)) screen_.canvas.copyToWindow(output_);
		drawnSize_ = {static_cast<float>(frame.width), static_cast<float>(frame.height)};
	}

	// A blit, which OpenGL ES 3 has too. The canvas's alpha is what blending left there, not the picture's: the
	// copy's is made opaque, so the ghosts' texels are the colours the window showed
	void keepBeforePicture() override {
		const int width = screen_.canvas.width(), height = screen_.canvas.height();
		if(!screen_.canvas.holds() || width < 1 || height < 1) {
			dropBeforePicture();
			return;
		}
		if(!before_.framebuffer.id() || before_.width != width || before_.height != height)
			allocateBefore(width, height);
		GLint framebuffer = 0;
		glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
		const bool scissor = glIsEnabled(GL_SCISSOR_TEST) == GL_TRUE;
		glDisable(GL_SCISSOR_TEST);
		screen_.canvas.copyToWindow(before_.framebuffer.id());
		glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
		glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		if(scissor) glEnable(GL_SCISSOR_TEST);
		glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(framebuffer));
		++beforeVersion_;
		quads_.setBeforePicture(before_.texture.id(), drawnSize_);
	}

	void dropBeforePicture() noexcept override {
		if(!before_.texture.id()) return;
		quads_.setBeforePicture(0, {});
		before_ = {};
		++beforeVersion_;
	}

	[[nodiscard]] std::vector<std::uint8_t> readBack(platform::PixelSize size) override {
		return readBackBuffer(size.width, size.height);
	}

	[[nodiscard]] std::size_t drawCalls() const noexcept override { return quads_.drawCalls(); }

	[[nodiscard]] detail::MaterialCounts materialCounts() const noexcept override { return quads_.materialCounts(); }

	void setOutputFramebuffer(unsigned framebuffer) noexcept override { output_ = framebuffer; }

	// A picture without the presentations has no ghosts either
	[[nodiscard]] std::vector<std::uint8_t> drawOffscreen(const detail::Frame& frame,
	                                                      platform::PixelSize size) override {
		detail::Frame picture = frame;
		if(!frame.presented) picture.ghosts = {};
		render(offscreen_, picture, size);
		return offscreen_.canvas.pixels();
	}

	[[nodiscard]] std::vector<std::uint8_t> drawFromScratch(const detail::Frame& frame,
	                                                        platform::PixelSize size) override {
		Canvas canvas;
		canvas.resize(size.width, size.height, quads_.limits().renderbufferSide);
		if(!canvas.holds()) return {}; // past the driver's limit: no pixels
		canvas.addStencil();
		canvas.bind();
		beginFrame(size.width, size.height);
		quads_.drawFromScratch(frame);
		return canvas.pixels();
	}

private:
	/// A canvas, and what changed since it was last drawn.
	struct Target {
		Canvas canvas;                    ///< What was drawn.
		std::optional<Rect> damage;       ///< What changed since, in window units.
		bool full = true;                 ///< Everything changed (or the canvas is new).
		int shaders = -1;                 ///< The shaders its pixels were drawn with: shapes (1), colour glyphs (2),
		                                  ///< materials (4).
		Light light{};                    ///< The light its materials were drawn in.
		bool reducedTransparency = false; ///< Its glass was drawn with transparency reduced.
		std::vector<Ghost> ghosts;        ///< The ghosts its pixels show.
		std::uint64_t before = 0;         ///< The before picture they were drawn from (beforeVersion_).
	};

	/// The copy of the window's frame the ghosts draw from (keepBeforePicture()).
	struct BeforePicture {
		Texture texture{};         ///< The copy: opaque, bottom row first.
		Framebuffer framebuffer{}; ///< Draws into it.
		int width = 0;             ///< In pixels.
		int height = 0;            ///< In pixels.
	};

	/// Makes the before picture's texture, of a canvas's size.
	/// @param width Its width, in pixels.
	/// @param height Its height, in pixels.
	void allocateBefore(int width, int height) {
		before_.texture = Texture::create();
		glBindTexture(GL_TEXTURE_2D, before_.texture.id());
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
		// Texel for pixel: a ghost at the size it was taken at shows exactly the pixels it was
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		if(!before_.framebuffer.id()) before_.framebuffer = Framebuffer::create();
		glBindFramebuffer(GL_FRAMEBUFFER, before_.framebuffer.id());
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, before_.texture.id(), 0);
		before_.width = width;
		before_.height = height;
	}

	/// Adds to a target where the ghosts it shows change: where those it drew were and where the frame's are,
	/// when they differ or the before picture changed.
	/// @param target The target.
	/// @param ghosts The frame's ghosts.
	void addGhostDamage(Target& target, std::span<const Ghost> ghosts) const {
		const auto same = [](const Ghost& a, const Ghost& b) {
			return a.from == b.from && a.at == b.at && a.alpha == b.alpha && a.flight == b.flight;
		};
		if(std::ranges::equal(target.ghosts, ghosts, same) && (ghosts.empty() || target.before == beforeVersion_))
			return;
		for(const Ghost& ghost : target.ghosts) detail::addTo(target.damage, ghost.at);
		for(const Ghost& ghost : ghosts) detail::addTo(target.damage, ghost.at);
		target.ghosts.assign(ghosts.begin(), ghosts.end());
		target.before = beforeVersion_;
	}

	/// Draws a picture without the presentations, while the geometry holds them: from scratch, so the geometry
	/// stays as it is for the next frame. The canvas is drawn whole the next time.
	/// @param target The target (the screenshots').
	/// @param frame The frame (not presented).
	/// @param size The target's size, in pixels.
	void drawUnpresented(Target& target, const detail::Frame& frame, platform::PixelSize size) {
		target.canvas.addStencil();
		target.canvas.bind();
		beginFrame(size.width, size.height);
		quads_.drawFromScratch(frame);
		target.full = true;
		target.damage.reset();
		target.shaders = -1;
		target.ghosts.clear();
	}

	/// Adds what changed to a target.
	/// @param target The target.
	/// @param frame The frame, with what the window knows changed.
	/// @param refreshed What refreshing the geometry found changed.
	static void addDamage(Target& target, const detail::Frame& frame, const detail::Refreshed& refreshed) {
		if(refreshed.damage) detail::addTo(target.damage, *refreshed.damage);
		if(frame.damage) detail::addTo(target.damage, *frame.damage);
		target.full = target.full || frame.damageAll;
	}

	/// Brings a target up to date: the frame's geometry refreshed, the damage given to every target, then this
	/// one drawn where it changed, or whole when it is new, most of it changed, or the frame needs other shaders.
	/// @param target The target.
	/// @param frame The frame.
	/// @param size The target's size, in pixels.
	/// @return Whether its canvas holds the frame; if not (a size past the driver's limit), see drawWithoutCanvas().
	bool render(Target& target, const detail::Frame& frame, platform::PixelSize size) {
		// The text's raster scale is the target's: a screenshot at another scale than the display records again
		const float pixelScale = static_cast<float>(size.width) / static_cast<float>(std::max(frame.width, 1));
		const detail::Refreshed refreshed = quads_.refresh(frame, pixelScale);
		addDamage(screen_, frame, refreshed);
		addDamage(offscreen_, frame, refreshed);

		const int shaders = (refreshed.shapes ? 1 : 0) + (refreshed.color ? 2 : 0) + (refreshed.materials ? 4 : 0);
		// Materials drawn in another light, or glass with transparency reduced or not, are drawn again
		const bool relit = refreshed.materials &&
		                   (target.light != frame.light || target.reducedTransparency != frame.reducedTransparency);
		const bool created = target.canvas.resize(size.width, size.height, quads_.limits().renderbufferSide);
		if(!target.canvas.holds()) {
			quads_.findGlass(frame, false, refreshed.glass);
			drawWithoutCanvas(target, frame, refreshed, size);
			return false;
		}
		if(&target == &offscreen_ && !frame.presented && refreshed.presented) {
			drawUnpresented(target, frame, size);
			return true;
		}
		addGhostDamage(target, frame.ghosts);
		// The screenshots' canvas always has one, as the frame drawn from scratch it is compared with does: a driver
		// may round the same quads otherwise (Mesa's llvmpipe on x86 takes its linear path only without one)
		if(refreshed.transformed || &target == &offscreen_) target.canvas.addStencil();
		target.canvas.bind();
		quads_.findGlass(frame, true, refreshed.glass);
		drawDamage(target, frame, refreshed, size, target.full || created || shaders != target.shaders || relit);
		target.full = false;
		target.damage.reset();
		target.shaders = shaders;
		target.light = frame.light;
		target.reducedTransparency = frame.reducedTransparency;
		return true;
	}

	/// Widens the pixels a frame draws so that each blurred glass part's reach (QuadRenderer::glassReaches()) is
	/// either wholly in them or not touched: its blur then reads only pixels drawn afresh.
	/// @param pixels The pixels the frame draws.
	/// @param frame The frame.
	/// @param size The framebuffer's size.
	/// @return The pixels, widened.
	PixelRect widenForGlass(PixelRect pixels, const detail::Frame& frame, platform::PixelSize size) const {
		std::vector<PixelRect> reaches;
		for(const Rect& reach : quads_.glassReaches(frame)) reaches.push_back(pixelsOf(reach, frame, size));
		for(bool widened = true; widened;) { // a reach taken in may touch another
			widened = false;
			for(const PixelRect& reach : reaches)
				if(overlaps(pixels, reach) && !holds(pixels, reach)) {
					pixels = unite(pixels, reach);
					widened = true;
				}
		}
		return pixels;
	}

	/// Draws a target's damage into its canvas (bound): whole if full or the damage covers most of it.
	/// @param target The target.
	/// @param frame The frame.
	/// @param refreshed What refreshing the geometry found: the shaders the frame needs.
	/// @param size The target's size, in pixels.
	/// @param full Whether everything is to be drawn anyway.
	void drawDamage(const Target& target, const detail::Frame& frame, const detail::Refreshed& refreshed,
	                platform::PixelSize size, bool full) {
		std::optional<PixelRect> pixels;
		if(!full && target.damage) {
			pixels = pixelsOf(*target.damage, frame, size);
			if(refreshed.glass) pixels = widenForGlass(*pixels, frame, size);
			const float share = static_cast<float>(pixels->width) * static_cast<float>(pixels->height) /
			                    (static_cast<float>(size.width) * static_cast<float>(size.height));
			full = share > fullFrameShare;
		}
		if(full) {
			beginFrame(size.width, size.height);
			quads_.draw(frame, std::nullopt, refreshed.shapes, refreshed.color, refreshed.materials);
		} else if(pixels && pixels->width > 0 && pixels->height > 0) {
			beginRegion(size.width, size.height, *pixels);
			quads_.draw(frame, regionOf(*pixels, frame, size), refreshed.shapes, refreshed.color, refreshed.materials);
			endRegion();
		}
	}

	/// A frame whose size has no canvas (below a pixel, or past the driver's largest renderbuffer): the window's
	/// is drawn whole straight into the window, a screenshot gets no pixels. Past the limit, logged once.
	/// @param target The target.
	/// @param frame The frame.
	/// @param refreshed What refreshing the geometry found.
	/// @param size The target's size, in pixels.
	void drawWithoutCanvas(Target& target, const detail::Frame& frame, const detail::Refreshed& refreshed,
	                       platform::PixelSize size) {
		target.full = true; // a canvas made later has none of it
		target.damage.reset();
		if(size.width < 1 || size.height < 1) return; // nothing to draw
		if(!std::exchange(warned_, true))
			log(LogLevel::Warning, "AffrescoUI: a frame of " + std::to_string(size.width) + "x" +
			                           std::to_string(size.height) + " pixels is larger than the driver's largest " +
			                           "renderbuffer (" + std::to_string(quads_.limits().renderbufferSide) +
			                           "): it is drawn without keeping it");
		if(&target != &screen_) return;
		glBindFramebuffer(GL_FRAMEBUFFER, output_);
		beginFrame(size.width, size.height);
		quads_.draw(frame, std::nullopt, refreshed.shapes, refreshed.color, refreshed.materials);
	}

	QuadRenderer quads_;              ///< Draws the panels.
	Target screen_;                   ///< The window's frames, copied to the window.
	Target offscreen_;                ///< Screenshots at a fixed scale.
	BeforePicture before_;            ///< See keepBeforePicture().
	std::uint64_t beforeVersion_ = 0; ///< Counts the before pictures kept and dropped.
	Vec2 drawnSize_{};                ///< The size of the window's last frame, in window units.
	unsigned output_ = 0;             ///< Where the window's frames are copied: see setOutputFramebuffer().
	bool warned_ = false;             ///< A frame past the driver's largest renderbuffer was logged.
};

} // namespace

std::unique_ptr<detail::Renderer> createRenderer(platform::ProcAddressLoader loader) {
	if(!loadFunctions(loader)) throw std::runtime_error("AffrescoUI: could not load the OpenGL functions");
	return std::make_unique<OpenGlRenderer>();
}

} // namespace affresco::gl
