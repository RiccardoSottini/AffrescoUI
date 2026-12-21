#pragma once

/// @file
/// PNG encoding (RGB and RGBA) and PPM reading, for pictures of the screen sent to peers and of an app's layers.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace affresco::detail {

/// An 8-bit RGB image, top row first.
struct RgbImage {
	int width = 0;                 ///< In pixels.
	int height = 0;                ///< In pixels.
	std::vector<std::uint8_t> rgb; ///< width * height * 3 bytes.
};

/// Reads a binary PPM (P6, maximum value 255), as Window::saveScreenshot writes it.
/// @param path The file.
/// @return The image, or std::nullopt if the file can't be read or isn't such a PPM.
[[nodiscard]] std::optional<RgbImage> readPpm(const std::filesystem::path& path);

/// Encodes an image as a PNG file: 8-bit RGB, each row filtered, then compressed with fixed-Huffman deflate.
///
/// Screens are mostly flat colour, which the filters turn into runs of zeros that compress well: no library needed.
/// @param width In pixels (at least 1).
/// @param height In pixels (at least 1).
/// @param rgb width * height * 3 bytes, top row first.
/// @return The file's bytes, or an empty string if @p rgb has the wrong size.
[[nodiscard]] std::string encodePng(int width, int height, std::span<const std::uint8_t> rgb);

/// Encodes an image with an alpha channel as a PNG file: 8-bit RGBA, straight (not premultiplied) alpha, filtered and
/// compressed as encodePng() does. A picture mostly clear (a layer's plane: what it changed, the rest transparent)
/// compresses to little more than its changed pixels.
/// @param width In pixels (at least 1).
/// @param height In pixels (at least 1).
/// @param rgba width * height * 4 bytes, top row first.
/// @return The file's bytes, or an empty string if @p rgba has the wrong size.
[[nodiscard]] std::string encodeRgbaPng(int width, int height, std::span<const std::uint8_t> rgba);

} // namespace affresco::detail
