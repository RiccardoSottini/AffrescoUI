#pragma once

/// @file
/// html: fonts and pictures written inside a file, as `data:` addresses.

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace affresco {
class Bitmap;
}

namespace affresco::html {

/// Bytes in base64.
/// @param bytes The bytes.
/// @return The text, padded with '='.
[[nodiscard]] std::string base64(std::string_view bytes);

/// A font as an address that holds it.
/// @param file The font's file.
/// @param characters The characters to keep: the rest of the font is left out.
/// @return The address; the whole font when it can't be cut down.
[[nodiscard]] std::string fontAddress(std::span<const unsigned char> file, std::span<const std::uint32_t> characters);

/// A picture's pixels as files and browsers have them.
/// @param picture The picture, whose own are premultiplied.
/// @return Red, green, blue and alpha of each, not premultiplied.
[[nodiscard]] std::vector<std::uint8_t> straightPixels(const Bitmap& picture);

/// A picture as an address that holds it, as a PNG.
/// @param picture The picture.
/// @param width The most pixels across it is shown in: it is made smaller, never larger. 0 for as it is.
/// @param height The most pixels down.
/// @return The address.
[[nodiscard]] std::string pictureAddress(const Bitmap& picture, int width, int height);

} // namespace affresco::html
