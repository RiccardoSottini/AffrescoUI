#pragma once

/// @file
/// detail::FontFile, FontFiles and FontFace: font files read once and shared, and one file at one size, opened
/// with FreeType (rasterising) and HarfBuzz (shaping).

#include "affresco/render/Font.hpp"

#include <ft2build.h>
#include FT_FREETYPE_H
#include <hb.h>

#include <cstddef>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace affresco::detail {

/// Frees FreeType and HarfBuzz objects, for std::unique_ptr.
struct TextLibraryDeleter {
	/// Frees a FreeType library. @param library It.
	void operator()(FT_Library library) const noexcept { FT_Done_FreeType(library); }
	/// Frees a FreeType face. @param face It.
	void operator()(FT_Face face) const noexcept { FT_Done_Face(face); }
	/// Frees a HarfBuzz font. @param font It.
	void operator()(hb_font_t* font) const noexcept { hb_font_destroy(font); }
	/// Frees a HarfBuzz buffer. @param buffer It.
	void operator()(hb_buffer_t* buffer) const noexcept { hb_buffer_destroy(buffer); }
};

using FreeTypeLibrary = std::unique_ptr<FT_LibraryRec_, TextLibraryDeleter>; ///< Owns a FreeType library.
using HarfBuzzBuffer = std::unique_ptr<hb_buffer_t, TextLibraryDeleter>;     ///< Owns a HarfBuzz buffer.

/// Starts a FreeType library: one per font, so fonts share no FreeType state.
/// @return The library.
/// @throws std::runtime_error If FreeType can't start (out of memory).
[[nodiscard]] FreeTypeLibrary startFreeType();

/// The bytes of a font file. FreeType and HarfBuzz point into them, so they never change once read.
struct FontFile {
	std::vector<unsigned char> bytes; ///< The whole file.
};

/// Reads font files, and shares a file's bytes between the fonts that use it at the same time (one file at
/// several sizes, or the same fallback for several fonts).
///
/// It doesn't own the files: each lives as long as a font that uses it. Main thread only, like the fonts.
class FontFiles {
public:
	/// The largest font file read, in bytes. Large CJK collections are about 100 MiB.
	static constexpr std::size_t largestFile = std::size_t{256} << 20;

	/// Reads a file, or shares it if a font uses it already.
	/// @param path The file: a regular file of at most largestFile bytes.
	/// @return Its bytes.
	/// @throws std::runtime_error If it isn't a regular file, is larger, or can't be read.
	[[nodiscard]] std::shared_ptr<const FontFile> read(const std::filesystem::path& path);
	/// The bytes of the files fonts use now, each counted once.
	[[nodiscard]] std::size_t bytes() const noexcept;

private:
	std::map<std::filesystem::path, std::weak_ptr<const FontFile>> files_; ///< By path; expired ones are dropped.
};

/// One font file opened at one pixel height: what a Font asks for its glyphs and shapes runs of text with.
///
/// Advances are HarfBuzz's, so they follow the outlines exactly at any size. Below a raster scale of 2
/// (Font::fitsPixels) outlines are hinted lightly, vertically only, so their rows land on pixel rows, and a glyph can
/// be rendered moved right by quarters of a pixel, so text drawn from whole pixel columns still lands within an eighth
/// of a pixel of its place; at 2 and above, and for colour glyphs, they are rendered unhinted, their exact shapes. A
/// face can rasterise denser than its size (its raster scale, for a HiDPI framebuffer): its bitmaps then have that
/// many texels per pixel, while its metrics and advances stay those of its size.
class FontFace {
public:
	/// A rendered glyph: FreeType's bitmap, valid until the face renders another one.
	struct Bitmap {
		const FT_Bitmap* pixels; ///< Grey coverage, or premultiplied BGRA for colour glyphs.
		int left;                ///< Its first column, from the pen position.
		int top;                 ///< Its first row, upwards from the baseline.
		bool color;              ///< Whether it is BGRA.
		unsigned shift = 0;      ///< Quarters of a pixel its outline was moved right before it was rendered.
	};

	/// What a face's size measures.
	enum class SizeOf {
		height, ///< From the top of its tallest glyph to the bottom of its deepest (a font's own size).
		em,     ///< Its em square (a fallback: the same em as the font's, so its text looks as large).
	};

	/// The size a face is opened at.
	struct Size {
		float pixels; ///< In pixels: more than 0, at most largestSize.
		SizeOf of;    ///< What it measures.
	};

	/// The largest size, in pixels. A document can ask for any size, but no glyph larger than an atlas page
	/// (GlyphAtlas::largestPage) can be drawn, and much larger sizes don't fit the integers FreeType and the atlas use.
	static constexpr float largestSize = 4096.0f;

	/// Opens a file at a size.
	/// @param library The FreeType library; it outlives the face.
	/// @param file The file's bytes, kept alive by the face.
	/// @param size The size.
	/// @param path Its path, for errors.
	/// @param style Bold or italic, synthesised from its outlines (not its colour glyphs).
	/// @param rasterScale Texels per pixel of its bitmaps: 1, or more for a denser framebuffer.
	/// @throws std::runtime_error If it isn't a usable scalable font, or the size (times @p rasterScale) is out of
	/// range.
	FontFace(FT_Library library, std::shared_ptr<const FontFile> file, Size size, const std::filesystem::path& path,
	         FontStyle style = {}, float rasterScale = 1.0f);
	/// Opens another face's file again, at its size and style, rasterising at another scale.
	/// @param library The FreeType library; it outlives the face.
	/// @param other The face: it shares its file's bytes.
	/// @param rasterScale Texels per pixel of its bitmaps.
	/// @throws std::runtime_error As the constructor above.
	FontFace(FT_Library library, const FontFace& other, float rasterScale);

	/// Its glyph for a character.
	/// @param codepoint The character.
	/// @return The glyph's index, or 0 if it has none.
	[[nodiscard]] unsigned glyphIndex(char32_t codepoint) const noexcept;
	/// The character of the glyph a name names (an icon font's "search", from its PostScript glyph names).
	/// @param name The glyph's name.
	/// @return The first character mapped to that glyph, or 0 if the face has no such name or no character for it.
	[[nodiscard]] char32_t codepointNamed(const std::string& name) const noexcept;
	/// Whether it has colour glyphs (a COLR table, as colour emoji fonts do).
	[[nodiscard]] bool hasColor() const noexcept { return color_; }
	/// The file's bytes, as read.
	[[nodiscard]] std::span<const unsigned char> bytes() const noexcept { return file_->bytes; }
	/// Pixels per font unit.
	[[nodiscard]] float scale() const noexcept { return scale_; }
	/// How large its em square is, in pixels.
	[[nodiscard]] float emPixels() const noexcept;
	/// Distance from the baseline to the top of the tallest glyph, in pixels.
	[[nodiscard]] float ascent() const noexcept;
	/// Distance from one baseline to the next, in pixels.
	[[nodiscard]] float lineHeight() const noexcept;
	/// A glyph's advance before shaping, in pixels.
	/// @param glyph The glyph's index.
	[[nodiscard]] float advance(unsigned glyph) const noexcept;
	/// The HarfBuzz font to shape with: positions come in font units (multiply by scale()).
	[[nodiscard]] hb_font_t* shaper() const noexcept { return shaper_.get(); }
	/// Texels per pixel of its bitmaps.
	[[nodiscard]] float rasterScale() const noexcept { return rasterScale_; }
	/// Renders a glyph.
	/// @param glyph The glyph's index.
	/// @param shift Quarters of a pixel (0 to 3) to move its outline right first. Only an outline of a face that fits
	/// pixels (Font::fitsPixels) and has no colour glyphs is moved: the bitmap's shift says whether it was. Its left
	/// then holds the whole pixels, its coverage the fraction.
	/// @return Its bitmap, in texels (rasterScale() per pixel), or nothing if it can't be rendered (a broken outline,
	/// out of memory).
	[[nodiscard]] std::optional<Bitmap> render(unsigned glyph, unsigned shift = 0) const noexcept;

private:
	/// Opens the file's outlines with FreeType, into face_.
	/// @param library The FreeType library.
	/// @param path The file's path, for errors.
	/// @throws std::runtime_error If FreeType can't read it, or it has no outlines.
	void openOutlines(FT_Library library, const std::filesystem::path& path);
	/// Sets face_'s size (size_ times rasterScale_), scale_ and color_.
	/// @param path The file's path, for errors.
	/// @throws std::runtime_error If the face has no height or the size is out of range.
	void setSize(const std::filesystem::path& path);
	/// Opens the file with HarfBuzz, into shaper_, styled as style_ asks.
	/// @param path The file's path, for errors.
	/// @throws std::runtime_error If HarfBuzz finds no glyphs in it.
	void openShaper(const std::filesystem::path& path);
	/// Whether its glyphs are hinted (lightly, vertically only): below a raster scale of 2 (Font::fitsPixels),
	/// and never in a face with colour glyphs.
	[[nodiscard]] bool hinted() const noexcept;
	/// Thickens or slants a glyph's outline in place, as its style asks.
	/// @param outline The outline, in 26.6 pixels.
	void synthesize(FT_Outline& outline) const noexcept;

	std::shared_ptr<const FontFile> file_; ///< Declared first, so the face and the font are freed before it.
	std::unique_ptr<FT_FaceRec_, TextLibraryDeleter> face_; ///< FreeType's face, pointing into file_.
	std::unique_ptr<hb_font_t, TextLibraryDeleter> shaper_; ///< HarfBuzz's font, pointing into file_.
	std::filesystem::path path_;                            ///< Its file's path, for errors.
	Size size_;                                             ///< The size it was opened at.
	float rasterScale_ = 1.0f;                              ///< See rasterScale().
	float scale_ = 0.0f;                                    ///< See scale().
	bool color_ = false;                                    ///< See hasColor().
	FontStyle style_;                                       ///< Synthesised when a glyph is rendered.
};

} // namespace affresco::detail
