/// @file
/// @brief Unit tests for the render module's size guards: which images fit the driver's largest texture or
/// renderbuffer (detail::fitsTexture), the canvas that refuses a size past it, reading back a size below a pixel, and
/// cropping a read-back image (detail::cropToRgba). None of them needs an OpenGL context: every refusal comes before
/// the first OpenGL call.

#include "detail/RgbCrop.hpp"
#include "detail/TextureLimits.hpp"
#include "gl/Context.hpp"

#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

using namespace affresco;

TEST_CASE("texture limits: a size fits from a pixel to the driver's largest side, on each side") {
	CHECK(detail::fitsTexture(1, 1, 2048));
	CHECK(detail::fitsTexture(2048, 2048, 2048));
	CHECK(detail::fitsTexture(8192, 20, 16384));
	CHECK_FALSE(detail::fitsTexture(2049, 1, 2048));
	CHECK_FALSE(detail::fitsTexture(1, 2049, 2048));
	CHECK_FALSE(detail::fitsTexture(20000, 800, 16384)); // a cached subtree taller than any texture
	CHECK_FALSE(detail::fitsTexture(0, 10, 2048));
	CHECK_FALSE(detail::fitsTexture(10, 0, 2048));
	CHECK_FALSE(detail::fitsTexture(-1, 10, 2048));
	CHECK_FALSE(detail::fitsTexture(10, std::numeric_limits<int>::min(), 2048));
	CHECK_FALSE(detail::fitsTexture(1, 1, 0)); // a limit of nothing allows nothing
}

TEST_CASE("texture limits: a driver that reports no limit gets the one every driver guarantees") {
	CHECK(detail::textureSideOrGuaranteed(16384) == 16384);
	CHECK(detail::textureSideOrGuaranteed(4096) == 4096);
	CHECK(detail::textureSideOrGuaranteed(0) == detail::guaranteedTextureSide);
	CHECK(detail::textureSideOrGuaranteed(-7) == detail::guaranteedTextureSide);
	CHECK(detail::guaranteedTextureSide == 2048); // OpenGL ES 3.0's minimum
	const detail::TextureLimits unread;
	CHECK(unread.textureSide == detail::guaranteedTextureSide);
	CHECK(unread.renderbufferSide == detail::guaranteedTextureSide);
}

TEST_CASE("texture limits: a canvas refuses a size below a pixel or past the driver's limit, before any OpenGL") {
	gl::Canvas canvas;
	CHECK_FALSE(canvas.resize(0, 600, 4096)); // nothing was held, so nothing is lost
	CHECK_FALSE(canvas.holds());
	CHECK_FALSE(canvas.resize(-3, -3, 4096));
	CHECK_FALSE(canvas.resize(4097, 600, 4096));
	CHECK_FALSE(canvas.resize(600, 5000, 4096));
	CHECK_FALSE(canvas.holds());
	CHECK(canvas.pixels().empty()); // a screenshot of it has no pixels
	canvas.copyToWindow();          // and copies nothing
}

TEST_CASE("texture limits: reading back a size below a pixel gives nothing, before any OpenGL") {
	CHECK(gl::readBackBuffer(0, 0).empty());
	CHECK(gl::readBackBuffer(-1, 600).empty());
	CHECK(gl::readBackBuffer(800, -600).empty());
	CHECK(gl::readBackBuffer(std::numeric_limits<int>::min(), std::numeric_limits<int>::min()).empty());
}

TEST_CASE("texture limits: cropping a read-back image copies the rectangle as opaque RGBA") {
	// 3 x 2 pixels, each byte its own index
	std::vector<std::uint8_t> rgb(std::size_t{3} * 2 * 3);
	for(std::size_t index = 0; index < rgb.size(); ++index) rgb[index] = static_cast<std::uint8_t>(index);
	const std::vector<std::uint8_t> crop = detail::cropToRgba(rgb, 3, {1, 1, 2, 1});
	CHECK(crop == std::vector<std::uint8_t>{12, 13, 14, 255, 15, 16, 17, 255});
	CHECK(detail::cropToRgba(rgb, 3, {0, 0, 3, 2}).size() == 3 * 2 * 4);
}

TEST_CASE("texture limits: cropping gives nothing for a rectangle below a pixel or outside the image") {
	const std::vector<std::uint8_t> rgb(std::size_t{4} * 4 * 3, 7);
	CHECK(detail::cropToRgba(rgb, 4, {0, 0, 0, 2}).empty());
	CHECK(detail::cropToRgba(rgb, 4, {0, 0, 2, -1}).empty());
	CHECK(detail::cropToRgba(rgb, 4, {-1, 0, 2, 2}).empty());
	CHECK(detail::cropToRgba(rgb, 4, {0, -1, 2, 2}).empty());
	CHECK(detail::cropToRgba(rgb, 4, {3, 0, 2, 2}).empty()); // past the right edge
	CHECK(detail::cropToRgba(rgb, 4, {0, 3, 2, 2}).empty()); // past the bottom
	CHECK(detail::cropToRgba(rgb, 4, {std::numeric_limits<int>::max(), 0, 2, 2}).empty());
	CHECK(detail::cropToRgba(rgb, 0, {0, 0, 1, 1}).empty());
	CHECK(detail::cropToRgba({}, 4, {0, 0, 1, 1}).empty()); // a renderer that read nothing back
	CHECK(detail::cropToRgba(rgb, 4, {2, 2, 2, 2}).size() == 16);
}
