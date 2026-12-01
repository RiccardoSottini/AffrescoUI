#pragma once

/// @file
/// @brief The CPU compositor: a document's layers flattened, tile by tile at any mip level. It is the reference the
/// GPU compositor is tested against, and what export, thumbnails and the eyedropper's "all layers" read.

#include "affresco/imaging/Document.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace affresco::imaging {

/// @brief Flattens a document's layers; keeps its scratch buffers between calls.
///
/// Groups are isolated (their layers composite together, then onto what is below with the group's mode, opacity and
/// mask). A clipped layer's coverage is multiplied by its base's: the alpha of the nearest unclipped layer below it,
/// after that layer's mask. An adjustment layer blends the adjusted colour below with its mode, opacity and mask.
class Compositor {
public:
	/// @brief A compositor of a document, which must outlive it.
	/// @param document The document.
	explicit Compositor(const Document& document);

	/// @brief Composites one tile.
	/// @param key The tile (level 0 full size; a level n tile covers 2^n times as much).
	/// @param out tilePixels pixels, straight alpha, top row first.
	void composite(const TileKey& key, std::span<Pixel> out);

private:
	/// @brief Composites a list of layers onto a backdrop.
	/// @param list The layers, the bottom first.
	/// @param key The tile.
	/// @param backdrop The backdrop, changed.
	/// @param depth The list's depth (0 the top level).
	void compositeList(const std::vector<std::uint64_t>& list, const TileKey& key, std::span<Pixel> backdrop,
	                   std::size_t depth);
	/// @brief Composites one layer onto a backdrop.
	/// @param layer The layer.
	/// @param key The tile.
	/// @param backdrop The backdrop, changed.
	/// @param depth The layer's depth.
	void compositeLayer(const Layer& layer, const TileKey& key, std::span<Pixel> backdrop, std::size_t depth);

	const Document& document_;               ///< The document.
	std::vector<std::vector<Pixel>> groups_; ///< A group's own pixels, per depth.
	std::vector<std::vector<float>> bases_;  ///< The clipping base's alpha, per depth.
};

/// @brief Reads pixels one at a time from a layer's image or the flattened document, keeping the tiles it read last.
class Sampler {
public:
	/// @brief A sampler of an image, or of every layer flattened.
	/// @param document The document, which must outlive the sampler and not change while it is used.
	/// @param image The image's id, or 0 for the flattened document.
	Sampler(const Document& document, std::uint64_t image);

	/// @brief The colour at a pixel (transparent outside the image).
	/// @param x Across.
	/// @param y Down.
	[[nodiscard]] Pixel at(int x, int y);

	/// @brief One whole tile's pixels.
	/// @param column The tile's column.
	/// @param row The tile's row.
	/// @return tilePixels pixels, valid until the next call.
	[[nodiscard]] std::span<const Pixel> tile(int column, int row);

private:
	/// @brief A tile read.
	struct Entry {
		int column = -1;           ///< Its column.
		int row = -1;              ///< Its row.
		std::uint64_t used = 0;    ///< When it was last read.
		std::vector<Pixel> pixels; ///< Its pixels.
	};

	static constexpr std::size_t kept = 16; ///< The tiles kept.

	const Document& document_;   ///< The document.
	const Image* image_;         ///< The image, or null for the flattened document.
	Compositor compositor_;      ///< Flattens tiles.
	std::vector<Entry> entries_; ///< The tiles kept.
	std::uint64_t clock_ = 0;    ///< Counts reads.
	std::size_t last_ = 0;       ///< The entry read last.
};

/// @brief A region of a document flattened into rgba8, straight alpha.
/// @param document The document.
/// @param level The mip level (the region in that level's pixels).
/// @param x The region's left.
/// @param y The region's top.
/// @param width Its width.
/// @param height Its height.
/// @return width × height × 4 bytes, top row first; none when the width or the height is 0 or less.
[[nodiscard]] std::vector<std::uint8_t> flatten(const Document& document, int level, int x, int y, int width,
                                                int height);

/// @brief A thumbnail: an image (a layer's, a mask, or the whole document for 0) fitted into a square, rgba8.
/// @param document The document.
/// @param image The image's id, or 0 for the flattened document.
/// @param side The square's side, 8 to 256.
/// @return side × side × 4 bytes, the image centred on transparency.
[[nodiscard]] std::vector<std::uint8_t> thumbnail(const Document& document, std::uint64_t image, int side);

} // namespace affresco::imaging
