#pragma once

/// @file
/// Operations on the current OpenGL context, so that no code outside src/gl calls OpenGL directly. Everything in
/// src/gl calls only what OpenGL 4.1 core and OpenGL ES 3.0 share, so one renderer runs on both backends.

#include "detail/TextureLimits.hpp"

#include <cstdint>
#include <limits>
#include <vector>

namespace affresco::gl {

using ProcAddressLoader = void* (*)(const char* name); ///< Looks an OpenGL function up by name.

/// Loads the functions of the current context: OpenGL 4.1 core, or OpenGL ES 3.0 (AFFRESCOUI_GL_BACKEND=gles3).
/// @param loader Looks the functions up.
/// @return false if the driver doesn't provide them.
[[nodiscard]] bool loadFunctions(ProcAddressLoader loader);

/// Reads the largest texture and renderbuffer sides the current context's driver allows.
/// @return The limits; detail::guaranteedTextureSide for one the driver doesn't report.
[[nodiscard]] detail::TextureLimits queryTextureLimits();

/// Starts a frame: full-framebuffer viewport, alpha blending, cleared to transparent black.
/// @param framebufferWidth In pixels.
/// @param framebufferHeight In pixels.
void beginFrame(int framebufferWidth, int framebufferHeight);

/// Reads the back buffer.
/// @param width In pixels.
/// @param height In pixels.
/// @return Tightly packed 8-bit RGB, top row first; empty for a size below a pixel.
[[nodiscard]] std::vector<std::uint8_t> readBackBuffer(int width, int height);

/// A rectangle of a framebuffer's pixels, counted from its bottom-left corner as OpenGL does.
struct PixelRect {
	int x = 0;      ///< Its left edge.
	int y = 0;      ///< Its bottom edge.
	int width = 0;  ///< Its width.
	int height = 0; ///< Its height.
};

/// Starts drawing only within a region of the current framebuffer: viewport, blending, the region cleared to
/// transparent black, and everything drawn clipped to it (scissor) until endRegion().
/// @param framebufferWidth In pixels.
/// @param framebufferHeight In pixels.
/// @param region The region.
void beginRegion(int framebufferWidth, int framebufferHeight, const PixelRect& region);

/// Ends beginRegion(): drawing is no longer clipped.
void endRegion();

/// An image that keeps what was drawn into it from frame to frame, so the next frame draws only what changed:
/// the window's frames go through one, then are copied to the window; screenshots for tests have their own.
///
/// Created and destroyed in its window's context (main thread).
class Canvas {
public:
	Canvas() = default;
	/// Deletes the image.
	~Canvas();
	Canvas(const Canvas&) = delete;
	Canvas& operator=(const Canvas&) = delete;
	Canvas(Canvas&&) = delete;
	Canvas& operator=(Canvas&&) = delete;

	/// Gives it a size, creating the image again if it has another one. A size below a pixel, or past the
	/// largest side the driver allows, frees the image instead: holds() is then false until a size that fits.
	/// @param width In pixels.
	/// @param height In pixels.
	/// @param largestSide The largest renderbuffer side the driver allows (detail::TextureLimits).
	/// @return true if the image was created or freed: what was drawn is gone.
	bool resize(int width, int height, int largestSide = std::numeric_limits<int>::max());
	/// Its width, in pixels (0 before the first resize()).
	[[nodiscard]] int width() const noexcept { return width_; }
	/// Its height, in pixels (0 before the first resize()).
	[[nodiscard]] int height() const noexcept { return height_; }
	/// Whether it has an image: the last resize() had a size the driver allows.
	[[nodiscard]] bool holds() const noexcept { return framebuffer_ != 0; }
	/// Gives it a depth and stencil buffer (the clips of turned and skewed panels, gl::StencilClips), once.
	/// Call after resize(): it keeps it at each size from then on.
	void addStencil();
	/// Draws into it from now on.
	void bind() const;
	/// Reads what was drawn, then draws into the window again.
	/// @return Tightly packed 8-bit RGB, top row first; empty if it holds no image.
	[[nodiscard]] std::vector<std::uint8_t> pixels() const;
	/// Copies it to the window's back buffer, then draws into the window again.
	/// @param target The framebuffer to copy to: the window's (0), or an embedding's.
	void copyToWindow(unsigned target = 0) const;

private:
	int width_ = 0, height_ = 0; ///< In pixels.
	unsigned framebuffer_ = 0;   ///< The framebuffer object; 0 before the first resize().
	unsigned color_ = 0;         ///< Its colour renderbuffer.
	unsigned depthStencil_ = 0;  ///< Its depth and stencil renderbuffer; 0 before addStencil().

	/// Gives the depth and stencil renderbuffer the canvas's size, attached to its framebuffer (bound).
	void storeStencil() const;
	/// Deletes the image and its framebuffer, if there are any.
	void release() noexcept;
};

} // namespace affresco::gl
