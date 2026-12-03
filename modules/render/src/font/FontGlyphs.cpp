/// @file
/// @brief Font::Data's glyphs: the face that has a code point, glyphs rasterised on demand into the atlas, and the
/// copies moved by a fraction of a pixel (Font::fitGlyph). The rest of Font is in Font.cpp.

#include "font/FontData.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <optional>
#include <vector>

namespace affresco {

namespace {

/// @brief Copies a rendered glyph's rows into an atlas page; colour ones from BGRA to RGBA.
/// @param bitmap The glyph.
/// @param page The page.
/// @param left Its first column there.
/// @param top Its first row there.
void copyInto(const FT_Bitmap& bitmap, detail::GlyphAtlas::Page& page, int left, int top) noexcept {
	const auto stride = static_cast<std::size_t>(page.size) * static_cast<std::size_t>(page.bytesPerTexel);
	for(unsigned row = 0; row < bitmap.rows; ++row) {
		const unsigned char* from =
		    bitmap.buffer + static_cast<std::size_t>(row) * static_cast<std::size_t>(bitmap.pitch);
		std::uint8_t* to = page.pixels.data() + (static_cast<std::size_t>(top) + row) * stride +
		                   static_cast<std::size_t>(left) * static_cast<std::size_t>(page.bytesPerTexel);
		if(page.bytesPerTexel == 1) {
			std::memcpy(to, from, bitmap.width);
			continue;
		}
		for(unsigned column = 0; column < bitmap.width; ++column, from += 4, to += 4) {
			to[0] = from[2];
			to[1] = from[1];
			to[2] = from[0];
			to[3] = from[3];
		}
	}
}

} // namespace

std::optional<std::size_t> Font::Data::faceFor(char32_t codepoint) const noexcept {
	for(std::size_t face = 0; face < faces.size(); ++face)
		if(faces[face].glyphIndex(codepoint) != 0) return face;
	return std::nullopt;
}

std::optional<std::size_t> Font::Data::colorFaceFor(char32_t codepoint) const noexcept {
	for(std::size_t face = 0; face < faces.size(); ++face)
		if(faces[face].hasColor() && faces[face].glyphIndex(codepoint) != 0) return face;
	return std::nullopt;
}

const Font::Glyph& Font::Data::glyph(std::size_t face, unsigned index) {
	const std::uint64_t key = glyphKey(face, index);
	if(const auto found = glyphs.find(key); found != glyphs.end()) return found->second;
	const std::optional<Glyph> added = rasterise(face, index, true);
	return glyphs.emplace(key, added ? *added : *question).first->second;
}

// What can't be moved (a colour glyph) or placed is remembered as the plain glyph, so it isn't tried each frame
const Font::Glyph& Font::Data::fitted(const Glyph& unmoved, unsigned shift) noexcept {
	const bool apart = rasterScale == 1.0f; // a font drawing itself leaves its Latin-1 page for measuring
	// NOLINTNEXTLINE(bugprone-return-const-ref-from-parameter): callers pass glyphs the font holds
	if((shift == 0 && !apart) || unmoved.face >= faces.size()) return unmoved;
	std::unordered_map<std::uint64_t, Glyph>& store = apart ? drawn : glyphs;
	const std::uint64_t key = glyphKey(unmoved.face, unmoved.index, shift);
	try {
		if(const auto found = store.find(key); found != store.end()) return found->second;
		const std::optional<Glyph> added = movedBitmap(unmoved, shift, apart);
		return store.emplace(key, added ? *added : unmoved).first->second;
	} catch(...) {
		// NOLINTNEXTLINE(bugprone-return-const-ref-from-parameter): callers pass glyphs the font holds
		return unmoved; // out of memory
	}
}

std::optional<Font::Glyph> Font::Data::movedBitmap(const Glyph& unmoved, unsigned shift, bool apart) {
	if(apart && drawnPage == 0) reserveDrawn();
	return apart && shift == 0 ? copyDrawn(unmoved)
	                           : rasterise(unmoved.face, unmoved.index, true, shift, apart ? drawnPage : 0);
}

// Rendering it again would give the same texels: they are copied, which costs a few rows of bytes, not FreeType's work
std::optional<Font::Glyph> Font::Data::copyDrawn(const Glyph& unmoved) {
	const Rect& uv = unmoved.uv;
	if(unmoved.color || uv.right <= uv.left || uv.bottom <= uv.top)
		return rasterise(unmoved.face, unmoved.index, true, 0, drawnPage); // no texels to copy
	const auto texels = static_cast<float>(atlas.pages(AtlasKind::coverage)[unmoved.page].size);
	const auto left = static_cast<int>(std::lround(uv.left * texels)),
	           top = static_cast<int>(std::lround(uv.top * texels));
	const auto width = static_cast<int>(std::lround(uv.right * texels)) - left;
	const auto height = static_cast<int>(std::lround(uv.bottom * texels)) - top;
	constexpr int padding = detail::GlyphAtlas::padding;
	const auto spot = spotFor(AtlasKind::coverage, glyphKey(unmoved.face, unmoved.index), width + padding,
	                          height + padding, true, drawnPage);
	if(!spot) return std::nullopt;

	// Taken after spotFor(), which may add a page and so move them
	std::vector<detail::GlyphAtlas::Page>& pages = atlas.pages(AtlasKind::coverage);
	const detail::GlyphAtlas::Page& from = pages[unmoved.page];
	detail::GlyphAtlas::Page& to = pages[spot->page];
	const int toLeft = spot->x + padding, toTop = spot->y + padding;
	for(int row = 0; row < height; ++row) {
		const auto source = from.pixels.begin() + (static_cast<std::ptrdiff_t>(top + row) * from.size + left);
		std::copy_n(source, width, to.pixels.begin() + (static_cast<std::ptrdiff_t>(toTop + row) * to.size + toLeft));
	}
	to.changes.push_back({toLeft, toTop, toLeft + width, toTop + height});

	Glyph glyph = unmoved;
	const auto texel = 1.0f / static_cast<float>(to.size);
	glyph.uv = Rect{static_cast<float>(toLeft) * texel, static_cast<float>(toTop) * texel,
	                static_cast<float>(toLeft + width) * texel, static_cast<float>(toTop + height) * texel};
	glyph.page = spot->page;
	return glyph;
}

void Font::Data::reserveDrawn() {
	drawnPage = static_cast<std::uint32_t>(atlas.pages(AtlasKind::coverage).size()); // set first: tried only once
	constexpr int padding = detail::GlyphAtlas::padding;
	std::vector<ReservedSpot> spots;
	spots.reserve(4 * latin1Count);
	for(char32_t codepoint = firstCodepoint; codepoint < firstCodepoint + latin1Count; ++codepoint) {
		const std::optional<LoadedBitmap> bitmap = loadedBitmap(codepoint);
		if(!bitmap ||
		   std::ranges::any_of(spots, [key = bitmap->key](const ReservedSpot& spot) { return spot.key == key; }))
			continue;
		for(unsigned shift = 0; shift < 4; ++shift) {
			// A move right by a fraction of a pixel takes one column more at most; the rows don't move
			const int across = bitmap->width + (shift == 0 ? 0 : 1) + padding, down = bitmap->height + padding;
			const auto spot = atlas.place(AtlasKind::coverage, across, down, spots.empty(), drawnPage);
			if(!spot && spots.empty()) return; // no room for the page: drawn glyphs go where they fit
			if(spot)
				spots.push_back({bitmap->key | (std::uint64_t{shift} << 62), static_cast<std::uint16_t>(spot->x),
				                 static_cast<std::uint16_t>(spot->y), static_cast<std::uint16_t>(across),
				                 static_cast<std::uint16_t>(down)});
		}
	}
	std::ranges::sort(spots, {}, &ReservedSpot::key);
	reserved = std::move(spots);
}

// The glyphs bakeLatin1() made, in its order: what the first page holds, whatever was measured since
std::optional<Font::Data::LoadedBitmap> Font::Data::loadedBitmap(char32_t codepoint) const noexcept {
	const auto face = faceFor(codepoint);
	if(!face && codepoint != U'?') return std::nullopt;
	const std::uint64_t key = glyphKey(face.value_or(0), faces[face.value_or(0)].glyphIndex(codepoint));
	const auto found = glyphs.find(key);
	if(found == glyphs.end() || found->second.color || found->second.page != 0) return std::nullopt;
	const Rect& uv = found->second.uv;
	const auto texels = static_cast<float>(atlas.pages(AtlasKind::coverage).front().size);
	const auto width = static_cast<int>(std::lround((uv.right - uv.left) * texels));
	const auto height = static_cast<int>(std::lround((uv.bottom - uv.top) * texels));
	if(width == 0 || height == 0) return std::nullopt; // a space: no texels
	return LoadedBitmap{key, width, height};
}

std::optional<detail::GlyphAtlas::Spot> Font::Data::spotFor(AtlasKind kind, std::uint64_t key, int width, int height,
                                                            bool mayAddPage, std::uint32_t firstPage) {
	if(kind == AtlasKind::coverage && firstPage != 0 && firstPage == drawnPage) {
		const auto kept = std::ranges::lower_bound(reserved, key, {}, &ReservedSpot::key);
		if(kept != reserved.end() && kept->key == key && std::cmp_less_equal(width, kept->width) &&
		   std::cmp_less_equal(height, kept->height))
			return detail::GlyphAtlas::Spot{drawnPage, kept->x, kept->y};
	}
	return atlas.place(kind, width, height, mayAddPage, firstPage);
}

std::optional<Font::Glyph> Font::Data::rasterise(std::size_t face, unsigned index, bool mayAddPage, unsigned shift,
                                                 std::uint32_t firstPage) {
	const detail::FontFace& from = faces[face];
	// A glyph with no texels names the page asked for, so a line stays one batch; but that page may never have been
	// made (the atlas was full when a font first drew), and a window uploads every page a glyph names
	const std::uint32_t namedPage = firstPage < atlas.pages(AtlasKind::coverage).size() ? firstPage : 0;
	Glyph glyph{Rect{}, Rect{}, from.advance(index), namedPage, false, 0, static_cast<std::uint32_t>(face), index};

	// A glyph that can't be rendered (a broken outline) draws nothing, and still moves the pen
	const auto bitmap = from.render(index, shift);
	if(bitmap && bitmap->shift != shift) return std::nullopt; // a colour glyph, or one that isn't an outline
	glyph.shift = static_cast<std::uint8_t>(shift);
	if(!bitmap || bitmap->pixels->width == 0 || bitmap->pixels->rows == 0 || bitmap->pixels->pitch < 0)
		return glyph; // spaces have no texels
	const auto width = static_cast<int>(bitmap->pixels->width), height = static_cast<int>(bitmap->pixels->rows);

	const AtlasKind kind = bitmap->color ? AtlasKind::color : AtlasKind::coverage;
	constexpr int padding = detail::GlyphAtlas::padding;
	const auto spot =
	    spotFor(kind, glyphKey(face, index, shift), width + padding, height + padding, mayAddPage, firstPage);
	if(!spot) return std::nullopt;

	detail::GlyphAtlas::Page& page = atlas.pages(kind)[spot->page];
	const int left = spot->x + padding, top = spot->y + padding;
	copyInto(*bitmap->pixels, page, left, top);
	page.changes.push_back({left, top, left + width, top + height});

	const auto texel = 1.0f / static_cast<float>(page.size);
	const float scale = rasterScale; // the bitmap is in texels, the quad in pixels
	const Rect texels{static_cast<float>(bitmap->left), static_cast<float>(-bitmap->top),
	                  static_cast<float>(bitmap->left + width), static_cast<float>(height - bitmap->top)};
	glyph.quad = Rect{texels.left / scale, texels.top / scale, texels.right / scale, texels.bottom / scale};
	glyph.uv = Rect{static_cast<float>(left) * texel, static_cast<float>(top) * texel,
	                static_cast<float>(left + width) * texel, static_cast<float>(top + height) * texel};
	glyph.page = spot->page;
	glyph.color = bitmap->color;
	return glyph;
}

} // namespace affresco
