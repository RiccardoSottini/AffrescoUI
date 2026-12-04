/// @file
/// @brief The imaging module's fast paths reach exactly what the plain code reached: Tile::uniform() in one compare,
/// mips per format and from uniform tiles, and the compositor with its per-row reads and the skip of absent tiles.
/// Each is compared, bit for bit, with the code it replaced, kept here as the reference, over seeded random and
/// special inputs (16-bit infinities, NaN, -0, subnormals, the largest half).

#include "affresco/imaging/Codec.hpp"
#include "affresco/imaging/Composite.hpp"
#include "affresco/imaging/Document.hpp"
#include "affresco/imaging/Image.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

using namespace affresco::imaging;

namespace {

/// @brief A small deterministic generator (a linear congruential one).
class Seeded {
public:
	/// @brief A generator from a seed.
	/// @param seed The seed.
	explicit Seeded(std::uint32_t seed) : state_(seed) {}

	/// @brief A whole number from 0 to below a bound.
	/// @param bound The bound, above 0.
	/// @return It.
	[[nodiscard]] std::uint32_t below(std::uint32_t bound) {
		state_ = state_ * 1664525u + 1013904223u;
		return (state_ >> 8) % bound;
	}

	/// @brief One chance in a number.
	/// @param in The number.
	[[nodiscard]] bool chance(std::uint32_t in) { return below(in) == 0; }

private:
	std::uint32_t state_; ///< The state.
};

/// @brief Half floats a hostile project's tile may hold: infinities, NaNs, both zeros, subnormals and the largest.
constexpr std::array<std::uint16_t, 12> specialHalves{0x7c00, 0xfc00, 0x7e00, 0x7c01, 0xfe00, 0x8000,
                                                      0x0000, 0x0001, 0x03ff, 0x8001, 0x7bff, 0xfbff};

/// @brief Writes random bytes into a tile: ordinary values most of the time, and for rgba16f some special halves.
/// @param tile The tile.
/// @param random The generator.
/// @param special Whether 16-bit special values are mixed in.
void scramble(Tile& tile, Seeded& random, bool special) {
	const std::span<std::uint8_t> bytes = tile.bytes();
	if(tile.format() != PixelFormat::rgba16f) {
		for(std::uint8_t& byte : bytes) {
			const std::uint32_t pick = random.below(8);
			byte = pick == 0 ? 0 : pick == 1 ? 255 : static_cast<std::uint8_t>(random.below(256));
		}
		return;
	}
	for(std::size_t at = 0; at + 1 < bytes.size(); at += 2) {
		std::uint16_t half = halfFromFloat(static_cast<float>(random.below(1200)) / 1000.0f - 0.1f);
		if(special && random.chance(6))
			half = specialHalves[random.below(static_cast<std::uint32_t>(specialHalves.size()))];
		else if(special && random.chance(40)) half = static_cast<std::uint16_t>(random.below(65536));
		bytes[at] = static_cast<std::uint8_t>(half & 0xffu);
		bytes[at + 1] = static_cast<std::uint8_t>(half >> 8);
	}
}

/// @brief A tile of a format: random, uniform (a random pixel everywhere), or uniform but for its last byte.
/// @param format The format.
/// @param random The generator.
/// @return The tile.
std::shared_ptr<const Tile> randomTile(PixelFormat format, Seeded& random) {
	auto tile = std::make_shared<Tile>(format);
	scramble(*tile, random, true);
	const std::uint32_t kind = random.below(3);
	if(kind == 0) return tile;
	const std::size_t size = bytesPerPixel(format);
	const std::span<std::uint8_t> bytes = tile->bytes();
	for(std::size_t offset = size; offset < bytes.size(); offset += size)
		std::memcpy(&bytes[offset], bytes.data(), size);
	if(kind == 2) bytes.back() = static_cast<std::uint8_t>(bytes.back() ^ 1u);
	return tile;
}

// ---- The references: the code each fast path replaced, unchanged ----

/// @brief The reference for Tile::uniform(): a compare of every pixel with the first, one at a time.
/// @param tile The tile.
/// @return Its pixel, if every pixel holds the same bytes.
std::optional<Pixel> referenceUniform(const Tile& tile) {
	const std::size_t size = bytesPerPixel(tile.format());
	const std::uint8_t* bytes = tile.bytes().data();
	for(std::size_t offset = size; offset < tile.bytes().size(); offset += size)
		if(std::memcmp(bytes + offset, bytes, size) != 0) return std::nullopt;
	return tile.pixel(0, 0);
}

/// @brief The reference for downsample(): every pixel through Tile::pixel() and Tile::setPixel().
/// @param children The four children (each may be null).
/// @param format The mip's format.
/// @return The mip, or null.
std::shared_ptr<Tile> referenceDownsample(const std::array<std::shared_ptr<const Tile>, 4>& children,
                                          PixelFormat format) {
	if(!children[0] && !children[1] && !children[2] && !children[3]) return nullptr;
	auto tile = std::make_shared<Tile>(format);
	constexpr int half = tileSize / 2;
	for(std::size_t index = 0; index < 4; ++index) {
		const Tile* child = children[index].get();
		if(child == nullptr) continue;
		const int left = static_cast<int>(index & 1) * half, top = static_cast<int>(index >> 1) * half;
		for(int y = 0; y < half; ++y)
			for(int x = 0; x < half; ++x) {
				Pixel sum;
				float weight = 0.0f;
				for(int corner = 0; corner < 4; ++corner) {
					const Pixel pixel = child->pixel(x * 2 + (corner & 1), y * 2 + (corner >> 1));
					const float alpha = format == PixelFormat::mask8 ? 1.0f : pixel.alpha;
					sum = {sum.red + pixel.red * alpha, sum.green + pixel.green * alpha, sum.blue + pixel.blue * alpha,
					       sum.alpha + pixel.alpha};
					weight += alpha;
				}
				const float scale = weight > 0.0f ? 1.0f / weight : 0.0f;
				tile->setPixel(left + x, top + y,
				               {sum.red * scale, sum.green * scale, sum.blue * scale, sum.alpha * 0.25f});
			}
	}
	return tile;
}

/// @brief The reference compositor: Compositor's compositeList(), compositeLayer() and sourceOf() as they were, a
/// pixel at a time through pixelOf().
class ReferenceCompositor {
public:
	/// @brief A compositor of a document, which must outlive it.
	/// @param document The document.
	explicit ReferenceCompositor(const Document& document) : document_(document) {
		const auto depths = static_cast<std::size_t>(std::max(document.limits().groupDepth, 0)) + 2;
		groups_.resize(depths);
		bases_.resize(depths);
	}

	/// @brief Composites one tile.
	/// @param key The tile.
	/// @param out tilePixels pixels.
	void composite(const TileKey& key, std::span<Pixel> out) {
		std::ranges::fill(out, Pixel{});
		compositeList(document_.structure().root, key, out, 0);
	}

private:
	/// @brief An image's tile, if there is the image and it has the tile. @param image The image, or nullptr.
	/// @param key The tile.
	[[nodiscard]] static std::shared_ptr<const Tile> tileOf(const Image* image, const TileKey& key) {
		return image != nullptr && image->contains(key) ? image->tile(key) : nullptr;
	}

	/// @brief A layer's own pixel, before its mask and its blend.
	/// @param layer The layer. @param pixels A pixel layer's tile, or nullptr. @param group A group's own pixels.
	/// @param backdrop What is below, which an adjustment changes. @param at The pixel's index in the tile.
	[[nodiscard]] static Pixel sourceOf(const Layer& layer, const Tile* pixels, const Pixel* group,
	                                    const Pixel& backdrop, std::size_t at) {
		switch(layer.kind) {
		case LayerKind::pixel:
			return pixelOf(pixels, static_cast<int>(at % tileSize), static_cast<int>(at / tileSize));
		case LayerKind::group:
			return group[at];
		case LayerKind::adjustment:
			return adjustPixel(layer.adjustment, backdrop);
		}
		return {};
	}

	/// @brief Composites a list of layers onto a backdrop.
	/// @param list The layers' ids, bottom first. @param key The tile. @param backdrop The pixels, changed.
	/// @param depth How deep in groups the list is; past the deepest kept, nothing is drawn.
	void compositeList(const std::vector<std::uint64_t>& list, const TileKey& key, std::span<Pixel> backdrop,
	                   std::size_t depth) {
		if(depth >= bases_.size()) return;
		std::vector<float>& base = bases_[depth];
		base.assign(tilePixels, 0.0f);
		for(const std::uint64_t id : list) {
			const Layer* layer = document_.layer(id);
			if(layer == nullptr) continue;
			if(!layer->clipped && !layer->visible) std::ranges::fill(base, 0.0f);
			if(layer->visible) compositeLayer(*layer, key, backdrop, depth);
		}
	}

	/// @brief Composites one layer onto a backdrop.
	/// @param layer The layer. @param key The tile. @param backdrop The pixels, changed.
	/// @param depth How deep in groups the layer is.
	void compositeLayer(const Layer& layer, const TileKey& key, std::span<Pixel> backdrop, std::size_t depth) {
		std::shared_ptr<const Tile> pixels;
		if(layer.kind == LayerKind::pixel) pixels = tileOf(document_.image(layer.pixels), key);
		const Image* maskImage = layer.mask != 0 && layer.maskEnabled ? document_.image(layer.mask) : nullptr;
		const std::shared_ptr<const Tile> mask = tileOf(maskImage, key);
		const Pixel* group = nullptr;
		if(layer.kind == LayerKind::group) {
			if(depth + 1 >= groups_.size()) return;
			groups_[depth + 1].assign(tilePixels, Pixel{});
			compositeList(layer.children, key, groups_[depth + 1], depth + 1);
			group = groups_[depth + 1].data();
		}
		std::vector<float>& base = bases_[depth];
		for(int y = 0; y < tileSize; ++y)
			for(int x = 0; x < tileSize; ++x) {
				const auto at = static_cast<std::size_t>(y) * tileSize + static_cast<std::size_t>(x);
				const float covered = maskImage == nullptr ? 1.0f : pixelOf(mask.get(), x, y).alpha;
				Pixel source = sourceOf(layer, pixels.get(), group, backdrop[at], at);
				const float own = (layer.kind == LayerKind::adjustment ? 1.0f : source.alpha) * covered;
				const float coverage = layer.clipped ? base[at] : 1.0f;
				if(!layer.clipped) base[at] = own;
				if(layer.kind == LayerKind::adjustment) source.alpha = backdrop[at].alpha;
				backdrop[at] = blendPixels(backdrop[at], source, layer.blend, layer.opacity * covered * coverage);
			}
	}

	const Document& document_;               ///< The document.
	std::vector<std::vector<Pixel>> groups_; ///< A group's own pixels, per depth.
	std::vector<std::vector<float>> bases_;  ///< The clipping base's alpha, per depth.
};

/// @brief The reference for flatten(): the same loop over the reference compositor.
/// @param document The document. @param level The level of detail. @param x The region's left, at that level.
/// @param y Its top. @param width Its width. @param height Its height. @return Its RGBA bytes, row by row.
std::vector<std::uint8_t> referenceFlatten(const Document& document, int level, int x, int y, int width, int height) {
	std::vector<std::uint8_t> out(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4, 0);
	ReferenceCompositor compositor(document);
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

/// @brief The reference for thumbnail() of the whole document (image 0): the top level flattened by the reference,
/// fitted into a square.
/// @param document The document. @param side The square's side, kept within 8 to 256.
/// @return The square's RGBA bytes, row by row.
std::vector<std::uint8_t> referenceThumbnail(const Document& document, int side) {
	side = std::clamp(side, 8, 256);
	int level = 0;
	while(std::max(document.width(), document.height()) > (tileSize << level)) ++level;
	const int width = std::max(1, document.width() >> level), height = std::max(1, document.height() >> level);
	const std::vector<std::uint8_t> top = referenceFlatten(document, level, 0, 0, width, height);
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
			std::copy_n(&top[offset(sx, sy, width)], 4,
			            &out[offset(x + (side - fittedWidth) / 2, y + (side - fittedHeight) / 2, side)]);
		}
	return out;
}

// ---- Random documents ----

/// @brief Whether two floats are the same value: equal (so +0 and -0 are), or both NaN.
/// @param left A float. @param right Another.
[[nodiscard]] bool same(float left, float right) { return left == right || (std::isnan(left) && std::isnan(right)); }

/// @brief Whether two tiles hold the same bytes, but for the sign of a NaN half: which NaN's sign an addition keeps
/// depends on the order the compiler gives its operands (it differs at -O1), and a NaN is no value to keep.
/// @param left A tile.
/// @param right Another, of the same format and size.
/// @return true if every byte is the same, or every differing pair of bytes is two rgba16f NaN halves.
[[nodiscard]] bool sameBytes(const Tile& left, const Tile& right) {
	const std::span<const std::uint8_t> one = left.bytes(), other = right.bytes();
	if(one.size() != other.size()) return false;
	if(left.format() != PixelFormat::rgba16f) return std::ranges::equal(one, other);
	const auto isNaN = [](std::uint16_t half) { return (half & 0x7c00u) == 0x7c00u && (half & 0x03ffu) != 0; };
	for(std::size_t at = 0; at + 1 < one.size(); at += 2) {
		const auto a = static_cast<std::uint16_t>(one[at] | (one[at + 1] << 8));
		const auto b = static_cast<std::uint16_t>(other[at] | (other[at + 1] << 8));
		const bool sameNaN = isNaN(a) && isNaN(b) && (a & 0x7fffu) == (b & 0x7fffu);
		if(a != b && !sameNaN) return false;
	}
	return true;
}

/// @brief Whether two pixels are the same, channel by channel. @param left A pixel. @param right Another.
[[nodiscard]] bool same(const Pixel& left, const Pixel& right) {
	return same(left.red, right.red) && same(left.green, right.green) && same(left.blue, right.blue) &&
	       same(left.alpha, right.alpha);
}

/// @brief Builds random layers into a structure.
class RandomLayers {
public:
	/// @brief A builder.
	/// @param random The generator, which must outlive it.
	/// @param width The document's width.
	/// @param height Its height.
	RandomLayers(Seeded& random, int width, int height) : random_(random), width_(width), height_(height) {}

	/// @brief Fills a list of layers (and their images) into a structure.
	/// @param structure The structure, changed.
	/// @param list The list, filled.
	/// @param parent The list's group, or 0.
	/// @param depth The list's depth.
	void fill(Structure& structure, std::vector<std::uint64_t>& list, std::uint64_t parent, int depth) {
		const std::uint32_t count = 2 + random_.below(4);
		for(std::uint32_t index = 0; index < count; ++index) {
			Layer layer;
			layer.id = structure.nextId++;
			layer.parent = parent;
			layer.name = "Layer";
			const std::uint32_t kind = random_.below(8);
			layer.kind = kind < 5 || (depth == 0 && index == 0) ? LayerKind::pixel
			             : kind < 6 && depth < 2                ? LayerKind::group
			                                                    : LayerKind::adjustment;
			fillContent(structure, layer, depth, index);
			fillSettings(structure, layer, index);
			list.push_back(layer.id);
			structure.layers[layer.id] = std::move(layer);
		}
	}

private:
	/// @brief A layer's content by its kind: a pixel layer's image, a group's layers, an adjustment's settings.
	/// @param structure The structure, changed.
	/// @param layer The layer, changed.
	/// @param depth Its list's depth.
	/// @param index Its place in its list.
	void fillContent(Structure& structure, Layer& layer, int depth, std::uint32_t index) {
		if(layer.kind == LayerKind::pixel) {
			// The bottom layer is often an opaque background, so the skip of absent tiles above it is reached
			const bool background = depth == 0 && index == 0 && !random_.chance(4);
			layer.pixels = structure.nextId++;
			structure.images[layer.pixels] =
			    image(random_.chance(3) ? PixelFormat::rgba16f : PixelFormat::rgba8, background);
		}
		if(layer.kind == LayerKind::group) fill(structure, layer.children, layer.id, depth + 1);
		if(layer.kind == LayerKind::adjustment) layer.adjustment = adjustment();
	}

	/// @brief A layer's settings: visibility, opacity (now and then not finite), blend mode, clipping and a mask.
	/// @param structure The structure, changed.
	/// @param layer The layer, changed.
	/// @param index Its place in its list.
	void fillSettings(Structure& structure, Layer& layer, std::uint32_t index) {
		layer.visible = !random_.chance(7);
		static constexpr std::array<float, 6> opacities{0.0f, 0.37f, 1.0f, 1.0f, 0.37f, 1.0f};
		layer.opacity = opacities[random_.below(static_cast<std::uint32_t>(opacities.size()))];
		if(random_.chance(40)) layer.opacity = random_.chance(2) ? INFINITY : NAN;
		layer.blend = static_cast<BlendMode>(random_.below(blendModeCount));
		if(random_.chance(3)) layer.blend = BlendMode::normal;
		layer.clipped = index > 0 && random_.chance(4);
		if(random_.chance(3)) {
			layer.mask = structure.nextId++;
			layer.maskEnabled = !random_.chance(4);
			structure.images[layer.mask] = image(PixelFormat::mask8, false);
		}
	}

	/// @brief A random image: each tile absent, uniform, or random.
	/// @param format Its format.
	/// @param background Whether every tile is an opaque uniform one.
	std::shared_ptr<Image> image(PixelFormat format, bool background) {
		auto made = std::make_shared<Image>(width_, height_, format);
		for(int row = 0; row < made->rows(); ++row)
			for(int column = 0; column < made->columns(); ++column) {
				if(background) {
					const Pixel colour{static_cast<float>(random_.below(256)) / 255.0f,
					                   static_cast<float>(random_.below(256)) / 255.0f,
					                   static_cast<float>(random_.below(256)) / 255.0f, 1.0f};
					made->setTile(column, row, Tile::filled(format, colour));
				} else if(!random_.chance(3)) made->setTile(column, row, randomTile(format, random_));
			}
		return made;
	}

	/// @brief A random adjustment.
	Adjustment adjustment() {
		Adjustment made;
		made.kind = static_cast<AdjustmentKind>(random_.below(adjustmentKindCount));
		made.gamma = 0.5f + static_cast<float>(random_.below(20)) / 10.0f;
		made.inputBlack = 0.1f, made.inputWhite = 0.9f;
		made.hue = static_cast<float>(random_.below(360)) - 180.0f;
		made.saturation = 0.3f, made.lightness = -0.2f;
		made.balance = {0.2f, -0.1f, 0.4f};
		made.brightness = 0.1f, made.contrast = 0.3f;
		made.curve = {{0.0f, 0.1f}, {0.5f, 0.7f}, {1.0f, 0.9f}};
		return made;
	}

	Seeded& random_; ///< The generator.
	int width_;      ///< The document's width.
	int height_;     ///< Its height.
};

/// @brief A random document of 300 × 260 (two by two tiles at level 0, the last partial).
/// @param seed Its seed.
/// @return It.
std::unique_ptr<Document> randomDocument(std::uint32_t seed) {
	Seeded random(seed);
	auto document = std::make_unique<Document>(300, 260);
	RandomLayers layers(random, 300, 260);
	document->changeStructure("Random", [&](Structure& structure) {
		structure.layers.clear();
		structure.root.clear();
		std::erase_if(structure.images, [](const auto& entry) { return entry.first != Document::selectionId; });
		layers.fill(structure, structure.root, 0, 0);
	});
	return document;
}

} // namespace

TEST_CASE("imaging tiles: uniform() in one compare equals the reference") {
	Seeded random(7u);
	for(const PixelFormat format : {PixelFormat::rgba8, PixelFormat::rgba16f, PixelFormat::mask8})
		for(int round = 0; round < 40; ++round) {
			const std::shared_ptr<const Tile> tile = randomTile(format, random);
			const std::optional<Pixel> fast = tile->uniform(), reference = referenceUniform(*tile);
			REQUIRE(fast.has_value() == reference.has_value());
			if(fast && reference) CHECK(same(*fast, *reference));
		}
	// Uniform but for the last byte, or the first: not uniform
	for(const PixelFormat format : {PixelFormat::rgba8, PixelFormat::rgba16f, PixelFormat::mask8}) {
		const auto tile = Tile::filled(format, {0.2f, 0.4f, 0.6f, 0.8f});
		CHECK(tile->uniform().has_value());
		CHECK(referenceUniform(*tile).has_value());
		tile->bytes().back() = static_cast<std::uint8_t>(tile->bytes().back() + 1u);
		CHECK_FALSE(tile->uniform().has_value());
		tile->bytes().back() = static_cast<std::uint8_t>(tile->bytes().back() - 1u);
		tile->bytes().front() = static_cast<std::uint8_t>(tile->bytes().front() + 1u);
		CHECK_FALSE(tile->uniform().has_value());
		CHECK(Tile(format).uniform() == Pixel{});
	}
}

TEST_CASE("imaging tiles: a byte reads as its division by 255, worked out at run time") {
	// The bytes' values come from a table made at compile time: each must be the division done now
	for(int value = 0; value < 256; ++value) {
		const volatile float divisor = 255.0f; // not folded at compile time
		const float divided = static_cast<float>(value) / divisor;
		const auto tile = Tile::filled(PixelFormat::rgba8, {});
		tile->bytes()[0] = tile->bytes()[3] = static_cast<std::uint8_t>(value);
		const auto mask = Tile::filled(PixelFormat::mask8, {});
		mask->bytes()[0] = static_cast<std::uint8_t>(value);
		CHECK(std::bit_cast<std::uint32_t>(tile->pixel(0, 0).red) == std::bit_cast<std::uint32_t>(divided));
		CHECK(std::bit_cast<std::uint32_t>(tile->pixel(0, 0).alpha) == std::bit_cast<std::uint32_t>(divided));
		CHECK(std::bit_cast<std::uint32_t>(mask->pixel(0, 0).alpha) == std::bit_cast<std::uint32_t>(divided));
	}
}

TEST_CASE("imaging tiles: mips are byte-identical to the reference downsample") {
	Seeded random(11u);
	for(const PixelFormat format : {PixelFormat::rgba8, PixelFormat::rgba16f, PixelFormat::mask8})
		for(int round = 0; round < 24; ++round) {
			std::array<std::shared_ptr<const Tile>, 4> children;
			for(auto& child : children)
				if(!random.chance(4)) child = randomTile(format, random);
			// Now and then a child of another format, which only a direct caller can give
			if(random.chance(8)) children[random.below(4)] = randomTile(PixelFormat::rgba16f, random);
			const auto fast = downsample(children, format), reference = referenceDownsample(children, format);
			REQUIRE(static_cast<bool>(fast) == static_cast<bool>(reference));
			if(!fast) continue;
			CHECK(fast->format() == reference->format());
			CHECK(sameBytes(*fast, *reference));
		}
	// Every special half as a whole uniform tile, and spread through a random one
	for(const std::uint16_t half : specialHalves) {
		const auto tile = std::make_shared<Tile>(PixelFormat::rgba16f);
		for(std::size_t at = 0; at + 1 < tile->bytes().size(); at += 2) {
			tile->bytes()[at] = static_cast<std::uint8_t>(half & 0xffu);
			tile->bytes()[at + 1] = static_cast<std::uint8_t>(half >> 8);
		}
		const std::array<std::shared_ptr<const Tile>, 4> children{tile, nullptr,
		                                                          randomTile(PixelFormat::rgba16f, random), tile};
		const auto fast = downsample(children, PixelFormat::rgba16f);
		const auto reference = referenceDownsample(children, PixelFormat::rgba16f);
		CHECK(sameBytes(*fast, *reference));
	}
	// The comparison lets a NaN's sign differ, and nothing else: not a zero's sign, not another bit
	Tile one(PixelFormat::rgba16f), other(PixelFormat::rgba16f);
	const auto write = [](Tile& tile, std::uint16_t first, std::uint16_t second) {
		tile.bytes()[0] = static_cast<std::uint8_t>(first & 0xffu);
		tile.bytes()[1] = static_cast<std::uint8_t>(first >> 8);
		tile.bytes()[2] = static_cast<std::uint8_t>(second & 0xffu);
		tile.bytes()[3] = static_cast<std::uint8_t>(second >> 8);
	};
	write(one, 0x7e00u, 0x3c00u);
	write(other, 0xfe00u, 0x3c00u);
	CHECK(sameBytes(one, other));
	write(other, 0xfe01u, 0x3c00u);
	CHECK_FALSE(sameBytes(one, other));
	write(one, 0x0000u, 0x3c00u);
	write(other, 0x8000u, 0x3c00u);
	CHECK_FALSE(sameBytes(one, other));
	write(other, 0x0000u, 0x3c01u);
	CHECK_FALSE(sameBytes(one, other));
	const Tile bytes(PixelFormat::rgba8);
	Tile changed(PixelFormat::rgba8);
	changed.bytes()[5] = 0x80u;
	CHECK_FALSE(sameBytes(bytes, changed));
}

TEST_CASE("imaging document: the compositor's fast paths equal the reference") {
	for(std::uint32_t seed = 1; seed <= 40; ++seed) {
		INFO("seed ", seed);
		const std::unique_ptr<Document> document = randomDocument(seed);
		Compositor compositor(*document);
		ReferenceCompositor reference(*document);
		std::vector<Pixel> fast(tilePixels), expected(tilePixels);
		for(int level = 0; level < 2; ++level)
			for(int row = 0; row <= (document->height() >> level) / tileSize; ++row)
				for(int column = 0; column <= (document->width() >> level) / tileSize; ++column) {
					compositor.composite({level, column, row}, fast);
					reference.composite({level, column, row}, expected);
					std::size_t differing = 0;
					for(std::size_t at = 0; at < tilePixels; ++at)
						if(!same(fast[at], expected[at])) ++differing;
					CHECK(differing == 0);
				}
		CHECK(flatten(*document, 0, -7, 3, 290, 250) == referenceFlatten(*document, 0, -7, 3, 290, 250));
		CHECK(flatten(*document, 1, 0, 0, 150, 130) == referenceFlatten(*document, 1, 0, 0, 150, 130));
		CHECK(thumbnail(*document, 0, 64) == referenceThumbnail(*document, 64));
	}
}

TEST_CASE("imaging document: an empty layer over a huge backdrop blends as the reference in every mode") {
	// An opaque backdrop made huge (but finite) by levels: soft light and the non-separable modes overflow on it, so
	// only normal mode may skip an empty tile
	for(std::size_t mode = 0; mode < blendModeCount; ++mode) {
		INFO("mode ", mode);
		Document document(40, 30);
		document.changeStructure("Huge", [&](Structure& structure) {
			structure.layers.clear();
			structure.root.clear();
			std::erase_if(structure.images, [](const auto& entry) { return entry.first != Document::selectionId; });
			const auto add = [&](Layer layer) {
				layer.id = structure.nextId++;
				layer.name = "Layer";
				structure.root.push_back(layer.id);
				structure.layers[layer.id] = std::move(layer);
			};
			Layer background;
			background.pixels = structure.nextId++;
			const auto filled = std::make_shared<Image>(40, 30, PixelFormat::rgba16f);
			filled->setTile(0, 0, Tile::filled(PixelFormat::rgba16f, {0.25f, -0.5f, 0.75f, 1.0f}));
			structure.images[background.pixels] = filled;
			add(std::move(background));
			Layer levels;
			levels.kind = LayerKind::adjustment;
			levels.adjustment.kind = AdjustmentKind::levels;
			levels.adjustment.outputBlack = levels.adjustment.outputWhite = 3e19f;
			add(std::move(levels));
			Layer empty;
			empty.pixels = structure.nextId++;
			empty.blend = static_cast<BlendMode>(mode);
			structure.images[empty.pixels] = std::make_shared<Image>(40, 30, PixelFormat::rgba8);
			add(std::move(empty));
		});
		std::vector<Pixel> fast(tilePixels), expected(tilePixels);
		Compositor(document).composite({0, 0, 0}, fast);
		ReferenceCompositor(document).composite({0, 0, 0}, expected);
		CHECK(same(fast[0], expected[0]));
		CHECK(std::ranges::equal(fast, expected,
		                         [](const Pixel& left, const Pixel& right) { return same(left, right); }));
	}
}

TEST_CASE("imaging document: flattening a region of no size gives no bytes") {
	const Document document(40, 30);
	CHECK(flatten(document, 0, 0, 0, 0, 10).empty());
	CHECK(flatten(document, 0, 0, 0, 10, 0).empty());
	CHECK(flatten(document, 0, 0, 0, -1, 10).empty());
	CHECK(flatten(document, 0, 0, 0, 10, -2147483647 - 1).empty());
	CHECK(flatten(document, 0, 0, 0, 2, 3).size() == 24);
}

TEST_CASE("imaging codec: an rgba8 image encodes as its pixels' bytes, as the per-pixel reference makes them") {
	// 300 by 270: partial tiles at the right and bottom, one tile absent, every byte value in every channel
	Image image(300, 270, PixelFormat::rgba8);
	Seeded random(23u);
	for(const auto& [column, row] : {std::pair{0, 0}, {1, 0}, {1, 1}}) {
		Tile& tile = image.writableTile(column, row);
		for(std::uint8_t& byte : tile.bytes()) byte = static_cast<std::uint8_t>(random.below(256));
	}
	std::vector<std::uint8_t> reference(std::size_t{300} * 270u * 4u, 0);
	for(int y = 0; y < 270; ++y)
		for(int x = 0; x < 300; ++x) {
			const auto tile = image.tile({0, x / tileSize, y / tileSize});
			if(!tile) continue;
			const Pixel pixel = tile->pixel(x % tileSize, y % tileSize);
			std::uint8_t* at =
			    reference.data() + (static_cast<std::size_t>(y) * 300u + static_cast<std::size_t>(x)) * 4u;
			at[0] = byteFromUnit(pixel.red), at[1] = byteFromUnit(pixel.green);
			at[2] = byteFromUnit(pixel.blue), at[3] = byteFromUnit(pixel.alpha);
		}
	const DecodedImage decoded = decodeImageFile(encodeImageFile(image, ImageFileFormat::png, std::nullopt), {});
	REQUIRE(decoded.image->format() == PixelFormat::rgba8);
	std::vector<std::uint8_t> bytes(reference.size(), 0);
	for(int y = 0; y < 270; ++y)
		for(int x = 0; x < 300; ++x) {
			const auto tile = decoded.image->tile({0, x / tileSize, y / tileSize});
			if(!tile) continue;
			const auto from = static_cast<std::size_t>((y % tileSize) * tileSize + x % tileSize) * 4;
			std::memcpy(bytes.data() + (static_cast<std::size_t>(y) * 300u + static_cast<std::size_t>(x)) * 4u,
			            tile->bytes().data() + from, 4);
		}
	CHECK(bytes == reference);
}
