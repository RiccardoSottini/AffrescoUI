#pragma once

/// @file
/// gl::BackdropBlur: what a frame drew behind a part with a backdrop, copied and blurred (Painter::drawBackdrop()).

#include "gl/Context.hpp"
#include "gl/GlObjects.hpp"

#include <array>
#include <cstddef>

namespace affresco::gl {

/// Blurs what the bound framebuffer holds behind a part with a backdrop, into a texture the part samples.
///
/// The area is copied as it is (a blit, which OpenGL ES 3 has too), made 2 or 4 times smaller, then blurred by a
/// Gaussian of fixed weights in two passes, across then down. Its textures are kept between frames and only ever
/// grown; its programs are linked the first time a frame blurs a backdrop. Samples past the area's edges take its edge.
class BackdropBlur {
public:
	/// Where the blurred copy is, for the part that samples it by its pixel (uBackdropArea and uBackdropLimit).
	struct Blurred {
		std::array<float, 4> area{};  ///< The framebuffer pixel its first texel starts at; texture units per pixel.
		std::array<float, 4> limit{}; ///< Its first and last texel centres, in texture units.
	};

	/// Copies an area of the bound framebuffer, blurs it, and binds the result on texture unit 2. Leaves the
	/// framebuffer, viewport, scissor, blending, stencil test, program, vertex array and active texture unit as they
	/// were.
	/// @param area The area, in framebuffer pixels counted from the bottom; not empty, within the framebuffer.
	/// @param sigma The blur's standard deviation, in framebuffer pixels.
	/// @param factor How much smaller the copy is made before it is blurred: 2 or 4.
	/// @return Where the result is.
	/// @throws std::runtime_error If a program fails to link.
	Blurred blur(const PixelRect& area, float sigma, int factor);

private:
	/// A texture of the blur's, and the framebuffer that draws into it.
	struct Target {
		Texture texture{};         ///< The texture: RGBA, linearly filtered, clamped.
		Framebuffer framebuffer{}; ///< Draws into it.
		int width = 0;             ///< In texels.
		int height = 0;            ///< In texels.
	};

	/// Grows a target to hold at least a size; never shrinks it.
	/// @param target The target.
	/// @param width The width it must hold.
	/// @param height The height it must hold.
	static void grow(Target& target, int width, int height);
	/// Links the programs and makes the empty vertex array, the first time.
	void prepare();

	Program downsample_{};           ///< Makes the copy smaller: the mean of each 2x2 or 4x4 square.
	Program blur_{};                 ///< One pass of the Gaussian, along a direction.
	VertexArray empty_{};            ///< Bound for the passes, which make their triangle from gl_VertexID.
	Target copy_{};                  ///< The area, as it is.
	std::array<Target, 2> passes_{}; ///< The smaller copy and the blur's passes, back and forth: the result is in [0].
};

} // namespace affresco::gl
