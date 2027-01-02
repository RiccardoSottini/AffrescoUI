#pragma once

/// @file
/// The fonts and the pictures of a page (Page::fonts, Page::images) as files, for a server that gives them out.

#include <cstdint>
#include <span>
#include <string>

namespace affresco {
class Bitmap;
} // namespace affresco

namespace affresco::html {

/// A font with only some characters.
/// @param file The font's file.
/// @param characters The characters to keep: the rest of the font is left out.
/// @return The new file's bytes; the whole font's when it can't be cut down.
[[nodiscard]] std::string fontSubset(std::span<const unsigned char> file, std::span<const std::uint32_t> characters);

/// A picture as a file.
/// @param picture The picture.
/// @return A PNG's bytes, with transparency and no compression.
[[nodiscard]] std::string pictureFile(const Bitmap& picture);

} // namespace affresco::html
