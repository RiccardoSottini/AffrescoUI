#pragma once

/// @file
/// @brief detail::cropToRgba: a rectangle of an image of RGB pixels (as a renderer reads them back) as opaque RGBA.

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace affresco::detail {

/// @brief A rectangle of an image, in pixels from its top left corner.
struct PixelArea {
	int left = 0;   ///< Its left edge.
	int top = 0;    ///< Its top edge.
	int width = 0;  ///< Its width.
	int height = 0; ///< Its height.
};

/// @brief Whether a rectangle has pixels and lies inside an image of tightly packed RGB pixels.
/// @param bytes The image's size, in bytes.
/// @param imageWidth Its width, in pixels.
/// @param area The rectangle.
/// @return Whether it does.
[[nodiscard]] inline bool fitsIn(std::size_t bytes, int imageWidth, const PixelArea& area) noexcept {
	if(area.width < 1 || area.height < 1 || area.left < 0 || area.top < 0) return false;
	// In 64 bits, so no sum of two sides overflows
	if(std::int64_t{area.left} + area.width > imageWidth) return false;
	const auto rows = bytes / 3 / static_cast<std::size_t>(imageWidth); // imageWidth >= 1 here
	return rows >= static_cast<std::size_t>(area.top) + static_cast<std::size_t>(area.height);
}

/// @brief Copies a rectangle of tightly packed RGB pixels as opaque RGBA.
/// @param rgb The whole image, top row first.
/// @param imageWidth Its width, in pixels.
/// @param area The rectangle: left, top, width and height in pixels, inside the image.
/// @return Its pixels, top row first; empty if the rectangle is below a pixel or not wholly inside the image.
[[nodiscard]] inline std::vector<std::uint8_t> cropToRgba(std::span<const std::uint8_t> rgb, int imageWidth,
                                                          const PixelArea& area) {
	if(!fitsIn(rgb.size(), imageWidth, area)) return {};
	std::vector<std::uint8_t> rgba(static_cast<std::size_t>(area.width) * static_cast<std::size_t>(area.height) * 4);
	std::size_t out = 0;
	for(int row = 0; row < area.height; ++row) {
		std::size_t in = (static_cast<std::size_t>(area.top + row) * static_cast<std::size_t>(imageWidth) +
		                  static_cast<std::size_t>(area.left)) *
		                 3;
		for(int column = 0; column < area.width; ++column, in += 3) {
			rgba[out++] = rgb[in];
			rgba[out++] = rgb[in + 1];
			rgba[out++] = rgb[in + 2];
			rgba[out++] = 255;
		}
	}
	return rgba;
}

} // namespace affresco::detail
