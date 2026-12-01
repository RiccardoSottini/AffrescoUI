/// @file
/// @brief The CPU compositor, flattening and thumbnails.

#include "affresco/imaging/Composite.hpp"

#include "compose/BlendFormulas.hpp"
#include "tiles/TileBytes.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace affresco::imaging {

namespace {

/// @brief An image's tile, if there is the image and it has the tile.
/// @param image The image, or nullptr.
/// @param key The tile.
/// @return The tile, or nullptr (which pixelOf() reads as transparent).
[[nodiscard]] std::shared_ptr<const Tile> tileOf(const Image* image, const TileKey& key) {
	return image != nullptr && image->contains(key) ? image->tile(key) : nullptr;
}

/// @brief A layer's mask, when it has one and it is enabled.
/// @param document The document.
/// @param layer The layer.
/// @return The mask, or nullptr.
[[nodiscard]] const Image* maskOf(const Document& document, const Layer& layer) {
	return layer.mask != 0 && layer.maskEnabled ? document.image(layer.mask) : nullptr;
}

/// @brief One row of a tile's pixels, read in its format (an absent tile reads as transparent).
/// @param tile The tile, or nullptr.
/// @param y The row.
/// @param row The pixels, filled.
void readRow(const Tile* tile, int y, std::span<Pixel, tileSize> row) noexcept {
	if(tile == nullptr) {
		std::ranges::fill(row, Pixel{});
		return;
	}
	detail::withFormat(tile->format(), [&](auto format) {
		constexpr std::size_t size = bytesPerPixel(format());
		const std::uint8_t* from = tile->bytes().data() + static_cast<std::size_t>(y) * tileSize * size;
		for(std::size_t x = 0; x < tileSize; ++x) row[x] = detail::readPixel<format()>(from + x * size);
	});
}

/// @brief One row of a mask's coverage: its pixels' alpha (an absent tile covers nothing).
/// @param mask The mask's tile, or nullptr.
/// @param y The row.
/// @param row The coverage, filled.
void readCoverage(const Tile* mask, int y, std::span<float, tileSize> row) noexcept {
	if(mask == nullptr) {
		std::ranges::fill(row, 0.0f);
		return;
	}
	detail::withFormat(mask->format(), [&](auto format) {
		constexpr std::size_t size = bytesPerPixel(format());
		const std::uint8_t* from = mask->bytes().data() + static_cast<std::size_t>(y) * tileSize * size;
		for(std::size_t x = 0; x < tileSize; ++x) row[x] = detail::readPixel<format()>(from + x * size).alpha;
	});
}

/// @brief Whether blending a transparent pixel in normal mode leaves a backdrop's pixel as it is (but for -0, which
/// becomes +0), so the blend can be skipped.
///
/// Why it is exact: blendPixels() takes sourceAlpha = clamped(0 * opacity), which is 0 for every opacity (clamped
/// turns NaN into 0), and backdropAlpha = 1, so alpha = 0 + 1 * (1 - 0) = 1; in normal mode the mixed colour is the
/// source's 0, so colour = 0 * 0 + 1 * 0 = +0 and each channel is (0 * 0 + 1 * 1 * below) / 1 = below + 0, which is
/// below itself, -0 becoming +0. Only normal mode: another mode's colour can overflow on a huge (finite) backdrop,
/// and 0 times infinity is NaN. Only a finite backdrop, to keep the proof simple.
/// @param backdrop The pixel below.
/// @param opacity The opacity blendPixels() would be given.
[[nodiscard]] bool keepsBackdrop(const Pixel& backdrop, float opacity) noexcept {
	const float sourceAlpha = clamped(Pixel{}.alpha * opacity);
	return sourceAlpha == 0.0f && backdrop.alpha == 1.0f && std::isfinite(backdrop.red) &&
	       std::isfinite(backdrop.green) && std::isfinite(backdrop.blue);
}

/// @brief A layer blended onto a tile's backdrop, a row at a time: per pixel exactly the steps of blending one pixel
/// (its coverage, its clipping base, then blendPixels()), with the layer's kind and the skip chosen once.
class Rows {
public:
	/// @brief The rows of a layer.
	/// @param layer The layer, which must outlive this.
	/// @param masked Whether its mask applies.
	/// @param base The clipping base's alpha at its depth, changed.
	/// @param backdrop The backdrop, changed.
	Rows(const Layer& layer, bool masked, std::span<float> base, std::span<Pixel> backdrop) noexcept
	    : layer_(layer), masked_(masked), base_(base), backdrop_(backdrop) {}

	/// @brief Blends one row.
	/// @tparam adjustment Whether the layer is an adjustment (its alpha is the backdrop's, its own coverage 1).
	/// @tparam skipsAbsent Whether its source is an absent tile in normal mode, so keepsBackdrop() may skip a blend.
	/// @tparam mode The layer's blend mode.
	/// @param row The row's first pixel index.
	/// @param sources The row's source pixels (the tile's, the group's, or the backdrop adjusted).
	/// @param covers The row's mask coverage (read only when masked).
	template <bool adjustment, bool skipsAbsent, BlendMode mode>
	void blend(std::size_t row, const Pixel* sources, std::span<const float, tileSize> covers) const noexcept {
		for(std::size_t x = 0; x < tileSize; ++x) {
			const std::size_t at = row + x;
			const float covered = masked_ ? covers[x] : 1.0f;
			const Pixel& read = sources[x];
			// An adjustment's own alpha is the backdrop's: it changes colours, not coverage
			const Pixel source{read.red, read.green, read.blue, adjustment ? backdrop_[at].alpha : read.alpha};
			const float own = (adjustment ? 1.0f : source.alpha) * covered;
			const float coverage = layer_.clipped ? base_[at] : 1.0f;
			if(!layer_.clipped) base_[at] = own;
			const float opacity = layer_.opacity * covered * coverage;
			Pixel& below = backdrop_[at];
			if constexpr(skipsAbsent)
				if(keepsBackdrop(below, opacity)) {
					below.red += 0.0f; // -0 becomes +0, as the blend makes it
					below.green += 0.0f;
					below.blue += 0.0f;
					continue;
				}
			below = detail::blendPixelsIn<mode>(below, source, opacity);
		}
	}

private:
	const Layer& layer_;        ///< The layer.
	bool masked_;               ///< Whether its mask applies.
	std::span<float> base_;     ///< The clipping base's alpha.
	std::span<Pixel> backdrop_; ///< The backdrop.
};

/// @brief An adjustment layer's sources for a row: each pixel of the backdrop adjusted.
/// @param layer The adjustment layer.
/// @param backdrop The row's backdrop.
/// @param sources The row's sources, set.
void adjustRow(const Layer& layer, std::span<const Pixel> backdrop, std::array<Pixel, tileSize>& sources) noexcept {
	// Each pixel's adjustment reads only its own backdrop, which only its own blend changes
	for(std::size_t x = 0; x < tileSize; ++x) sources[x] = adjustPixel(layer.adjustment, backdrop[x]);
}

/// @brief Blends a row of a layer, with the loop of its kind, its mode and whether it may skip chosen once.
/// @param rows The layer's rows.
/// @param layer The layer.
/// @param absent Whether it is a pixel layer whose tile is absent.
/// @param row The row's first pixel index.
/// @param source The row's source pixels.
/// @param covers The row's mask coverage.
void blendRow(const Rows& rows, const Layer& layer, bool absent, std::size_t row, const Pixel* source,
              std::span<const float, tileSize> covers) noexcept {
	detail::withBlendMode(layer.blend, [&](auto mode) {
		if(layer.kind == LayerKind::adjustment) return rows.blend<true, false, mode()>(row, source, covers);
		if constexpr(mode() == BlendMode::normal)
			if(absent) return rows.blend<false, true, mode()>(row, source, covers);
		rows.blend<false, false, mode()>(row, source, covers);
	});
}

} // namespace

Compositor::Compositor(const Document& document) : document_(document) {
	const auto depths = static_cast<std::size_t>(std::max(document.limits().groupDepth, 0)) + 2;
	groups_.resize(depths);
	bases_.resize(depths);
}

void Compositor::composite(const TileKey& key, std::span<Pixel> out) {
	std::ranges::fill(out, Pixel{});
	compositeList(document_.structure().root, key, out, 0);
}

void Compositor::compositeList(const std::vector<std::uint64_t>& list, const TileKey& key, std::span<Pixel> backdrop,
                               std::size_t depth) {
	if(depth >= bases_.size()) return; // deeper than the limits allow: never made by a Document
	std::vector<float>& base = bases_[depth];
	base.assign(tilePixels, 0.0f);
	for(const std::uint64_t id : list) {
		const Layer* layer = document_.layer(id);
		if(layer == nullptr) continue;
		if(!layer->clipped && !layer->visible) std::ranges::fill(base, 0.0f);
		if(layer->visible) compositeLayer(*layer, key, backdrop, depth);
	}
}

void Compositor::compositeLayer(const Layer& layer, const TileKey& key, std::span<Pixel> backdrop, std::size_t depth) {
	std::shared_ptr<const Tile> pixels;
	if(layer.kind == LayerKind::pixel) pixels = tileOf(document_.image(layer.pixels), key);
	const Image* maskImage = maskOf(document_, layer);
	const std::shared_ptr<const Tile> mask = tileOf(maskImage, key);
	const Pixel* group = nullptr;
	if(layer.kind == LayerKind::group) {
		if(depth + 1 >= groups_.size()) return;
		groups_[depth + 1].assign(tilePixels, Pixel{});
		compositeList(layer.children, key, groups_[depth + 1], depth + 1);
		group = groups_[depth + 1].data();
	}
	// The layer's kind, its tile's format and whether it has a mask are read once a row, not once a pixel
	std::array<Pixel, tileSize> sources{};
	std::array<float, tileSize> covers{};
	const bool absent = layer.kind == LayerKind::pixel && !pixels;
	const Rows rows{layer, maskImage != nullptr, bases_[depth], backdrop};
	for(int y = 0; y < tileSize; ++y) {
		const std::size_t row = static_cast<std::size_t>(y) * tileSize;
		if(maskImage != nullptr) readCoverage(mask.get(), y, covers);
		const Pixel* source = group != nullptr ? group + row : sources.data();
		if(layer.kind == LayerKind::pixel && !absent) readRow(pixels.get(), y, sources);
		if(layer.kind == LayerKind::adjustment) adjustRow(layer, backdrop.subspan(row, tileSize), sources);
		blendRow(rows, layer, absent, row, source, covers);
	}
}

Sampler::Sampler(const Document& document, std::uint64_t image)
    : document_(document), image_(image != 0 ? document.image(image) : nullptr), compositor_(document) {
	entries_.resize(kept);
}

Pixel Sampler::at(int x, int y) {
	if(x < 0 || y < 0 || x >= document_.width() || y >= document_.height()) return {};
	const Entry& last = entries_[last_];
	const auto at = static_cast<std::size_t>(y % tileSize) * tileSize + static_cast<std::size_t>(x % tileSize);
	if(last.column == x / tileSize && last.row == y / tileSize) return last.pixels[at];
	return tile(x / tileSize, y / tileSize)[at];
}

std::span<const Pixel> Sampler::tile(int column, int row) {
	++clock_;
	std::size_t oldest = 0;
	for(std::size_t index = 0; index < entries_.size(); ++index) {
		Entry& entry = entries_[index];
		if(entry.column == column && entry.row == row) {
			entry.used = clock_, last_ = index;
			return entry.pixels;
		}
		if(entry.used < entries_[oldest].used) oldest = index;
	}
	Entry& entry = entries_[oldest];
	entry.column = column, entry.row = row, entry.used = clock_, last_ = oldest;
	entry.pixels.resize(tilePixels);
	if(image_ == nullptr) {
		compositor_.composite({0, column, row}, entry.pixels);
		return entry.pixels;
	}
	const std::shared_ptr<const Tile> source = image_->tile({0, column, row});
	for(int y = 0; y < tileSize; ++y)
		for(int x = 0; x < tileSize; ++x)
			entry.pixels[static_cast<std::size_t>(y) * tileSize + static_cast<std::size_t>(x)] =
			    pixelOf(source.get(), x, y);
	return entry.pixels;
}

std::vector<std::uint8_t> flatten(const Document& document, int level, int x, int y, int width, int height) {
	if(width <= 0 || height <= 0) return {}; // a negative size would wrap to a huge allocation
	std::vector<std::uint8_t> out(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4, 0);
	Compositor compositor(document);
	std::vector<Pixel> tile(tilePixels);
	const int levelWidth = std::max(1, document.width() >> level),
	          levelHeight = std::max(1, document.height() >> level);
	const int right = std::min(x + width, levelWidth), bottom = std::min(y + height, levelHeight);
	for(int row = std::max(y, 0) / tileSize; row * tileSize < bottom; ++row)
		for(int column = std::max(x, 0) / tileSize; column * tileSize < right; ++column) {
			compositor.composite({level, column, row}, tile);
			const int top = std::max(row * tileSize, y), left = std::max(column * tileSize, x);
			for(int py = top; py < std::min((row + 1) * tileSize, bottom); ++py)
				for(int px = left; px < std::min((column + 1) * tileSize, right); ++px) {
					const Pixel& pixel =
					    tile[static_cast<std::size_t>((py - row * tileSize) * tileSize + px - column * tileSize)];
					std::uint8_t* to = &out[(static_cast<std::size_t>(py - y) * static_cast<std::size_t>(width) +
					                         static_cast<std::size_t>(px - x)) *
					                        4];
					to[0] = byteFromUnit(pixel.red), to[1] = byteFromUnit(pixel.green);
					to[2] = byteFromUnit(pixel.blue), to[3] = byteFromUnit(pixel.alpha);
				}
		}
	return out;
}

std::vector<std::uint8_t> thumbnail(const Document& document, std::uint64_t image, int side) {
	side = std::clamp(side, 8, 256);
	const Image* source = image != 0 ? document.image(image) : nullptr;
	if(image != 0 && source == nullptr) return std::vector<std::uint8_t>(static_cast<std::size_t>(side * side) * 4, 0);
	// The top mip level holds the whole image in one tile
	int level = 0;
	while(std::max(document.width(), document.height()) > (tileSize << level)) ++level;
	const int width = std::max(1, document.width() >> level), height = std::max(1, document.height() >> level);
	std::vector<std::uint8_t> top;
	if(source == nullptr) top = flatten(document, level, 0, 0, width, height);
	const std::shared_ptr<const Tile> tile = source != nullptr ? source->tile({level, 0, 0}) : nullptr;
	const float scale = static_cast<float>(std::max(width, height)) / static_cast<float>(side);
	const int fittedWidth = std::max(1, static_cast<int>(static_cast<float>(width) / scale));
	const int fittedHeight = std::max(1, static_cast<int>(static_cast<float>(height) / scale));
	std::vector<std::uint8_t> out(static_cast<std::size_t>(side * side) * 4, 0);
	const auto offset = [](int column, int row, int stride) {
		return (static_cast<std::size_t>(row) * static_cast<std::size_t>(stride) + static_cast<std::size_t>(column)) *
		       4;
	};
	for(int y = 0; y < fittedHeight; ++y)
		for(int x = 0; x < fittedWidth; ++x) {
			const int sx = std::min(width - 1, static_cast<int>((static_cast<float>(x) + 0.5f) * scale));
			const int sy = std::min(height - 1, static_cast<int>((static_cast<float>(y) + 0.5f) * scale));
			std::uint8_t* to = &out[offset(x + (side - fittedWidth) / 2, y + (side - fittedHeight) / 2, side)];
			if(source == nullptr) {
				std::copy_n(&top[offset(sx, sy, width)], 4, to);
				continue;
			}
			Pixel pixel = pixelOf(tile.get(), sx, sy);
			if(source->format() == PixelFormat::mask8) pixel = {pixel.alpha, pixel.alpha, pixel.alpha, 1.0f};
			to[0] = byteFromUnit(pixel.red), to[1] = byteFromUnit(pixel.green);
			to[2] = byteFromUnit(pixel.blue), to[3] = byteFromUnit(pixel.alpha);
		}
	return out;
}

} // namespace affresco::imaging
