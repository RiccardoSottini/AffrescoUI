/// @file
/// @brief The compositor keeps its exact pixels in every blend mode: seeded layers of noise (some pixels translucent,
/// some brighter than white in 16-bit floats, a tile left absent), one in each mode at its own opacity, one clipped,
/// one hidden, and a group, composited at full size and at half; each result pinned by a hash of its floats' bytes.
/// The hashes were recorded on the code before the blend formulas were made one per mode, so any change in a single
/// bit shows here. They hold where they were recorded (clang on 64-bit Arm Apple systems): another compiler may fuse
/// a multiply and an add differently, so elsewhere the composite runs and only its hash is shown.

#include "affresco/imaging/Composite.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <span>
#include <vector>

using namespace affresco::imaging;

namespace {

constexpr int side = 300; ///< The image's width and height: two by two tiles, the last ones partial.

/// @brief A small deterministic generator (a linear congruential one), so the image is the same on every platform.
class Seeded {
public:
	/// @brief A generator from a seed.
	/// @param seed The seed.
	explicit Seeded(std::uint32_t seed) : state_(seed) {}

	/// @brief A value from 0 to a top, in steps of a 1,000th.
	/// @param top The top.
	/// @return It.
	[[nodiscard]] float upTo(float top) {
		state_ = state_ * 1664525u + 1013904223u;
		return static_cast<float>((state_ >> 8) % 1001u) / 1000.0f * top;
	}

private:
	std::uint32_t state_; ///< The state.
};

/// @brief Paints a layer with noise, but for its bottom right tile.
/// @param document The document.
/// @param layer The layer.
/// @param random The generator.
/// @param bright The brightest a channel gets (above 1 only kept in 16-bit floats).
void paintNoise(Document& document, std::uint64_t layer, Seeded& random, float bright) {
	const std::uint64_t pixels = document.layer(layer)->pixels;
	document.begin("Paint");
	for(int y = 0; y < side; ++y)
		for(int x = 0; x < side; ++x) {
			if(x >= tileSize && y >= tileSize) continue;
			const Pixel pixel{random.upTo(bright), random.upTo(bright), random.upTo(bright),
			                  x % 7 == 0 ? 1.0f : random.upTo(1.0f)};
			document.editTile(pixels, x / tileSize, y / tileSize).setPixel(x % tileSize, y % tileSize, pixel);
		}
	document.commit();
}

/// @brief A document of a layer in each blend mode over a background, a clipped layer, a hidden one and a group.
/// @param format Its format.
/// @return The document.
Document layered(PixelFormat format) {
	Document document(side, side, {}, format);
	Seeded random(20261130u);
	const float bright = format == PixelFormat::rgba16f ? 1.4f : 1.0f;
	paintNoise(document, document.activeLayer()->id, random, bright);
	for(std::size_t mode = 0; mode < blendModeCount; ++mode) {
		const std::uint64_t id = document.addPixelLayer("Layer");
		paintNoise(document, id, random, bright);
		document.changeStructure("Settings", [&](Structure& changed) {
			Layer& layer = changed.layers.at(id);
			layer.blend = static_cast<BlendMode>(mode);
			layer.opacity = 0.35f + 0.05f * static_cast<float>(mode);
			layer.clipped = mode == 3;
			layer.visible = mode != 9;
		});
	}
	const std::uint64_t group = document.addGroup("Group");
	const std::uint64_t inside = document.addPixelLayer("Inside");
	paintNoise(document, inside, random, bright);
	document.changeStructure("Group", [&](Structure& changed) {
		changed.root.erase(std::ranges::find(changed.root, inside));
		changed.layers.at(inside).parent = group;
		changed.layers.at(group).children.push_back(inside);
		changed.layers.at(inside).blend = BlendMode::difference;
		changed.layers.at(group).blend = BlendMode::overlay;
		changed.layers.at(group).opacity = 0.8f;
	});
	return document;
}

/// @brief An FNV-1a hash of a document composited at full size and at half, every tile's floats' bytes in order.
/// @param format The document's format.
/// @return The hash.
std::uint64_t hashOf(PixelFormat format) {
	const Document document = layered(format);
	Compositor compositor(document);
	std::vector<Pixel> pixels(tilePixels);
	std::uint64_t hash = 14695981039346656037u;
	for(const TileKey key :
	    {TileKey{0, 0, 0}, TileKey{0, 1, 0}, TileKey{0, 0, 1}, TileKey{0, 1, 1}, TileKey{1, 0, 0}}) {
		compositor.composite(key, pixels);
		for(const Pixel& pixel : pixels)
			for(const float channel : {pixel.red, pixel.green, pixel.blue, pixel.alpha}) {
				const auto bits = std::bit_cast<std::uint32_t>(channel);
				for(int shift = 0; shift < 32; shift += 8) hash = (hash ^ ((bits >> shift) & 0xffu)) * 1099511628211u;
			}
	}
	return hash;
}

/// @brief Whether this build is where the hashes were recorded.
constexpr bool recordedHere =
#if defined(__APPLE__) && defined(__aarch64__) && defined(__clang__)
    true;
#else
    false;
#endif

} // namespace

TEST_CASE("imaging compositor: every blend mode keeps its exact pixels") {
	const std::uint64_t eight = hashOf(PixelFormat::rgba8);
	const std::uint64_t sixteen = hashOf(PixelFormat::rgba16f);
	if constexpr(recordedHere) {
		CHECK(eight == 16636082225923145529u);
		CHECK(sixteen == 14942268350035112143u);
	} else MESSAGE(eight, "u, ", sixteen, "u");
}
