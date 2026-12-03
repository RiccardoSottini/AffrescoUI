/// @file
/// @brief The filters keep their exact pixels: each kind on a seeded image (blocks of colour, some translucent, some
/// absent), in 8 bits and in 16-bit floats, with and without a soft selection, each pinned by a hash of every
/// resulting tile's bytes. The hashes were recorded on the code before a filter's tile was split into its kinds, so
/// any change in a single byte shows here. They hold where they were recorded (clang on 64-bit Arm Apple systems):
/// another compiler may fuse a multiply and an add differently, so elsewhere each filter runs and only its hash is
/// shown.

#include "affresco/imaging/Filter.hpp"
#include "affresco/imaging/Selection.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

using namespace affresco::imaging;

namespace {

/// @brief A small deterministic generator (a linear congruential one), so the image is the same on every platform.
class Seeded {
public:
	/// @brief A generator from a seed.
	/// @param seed The seed.
	explicit Seeded(std::uint32_t seed) : state_(seed) {}

	/// @brief A whole number from 0 to below a bound.
	/// @param bound The bound, above 0.
	/// @return It.
	[[nodiscard]] int below(int bound) {
		state_ = state_ * 1664525u + 1013904223u;
		return static_cast<int>((state_ >> 8) % static_cast<std::uint32_t>(bound));
	}

private:
	std::uint32_t state_; ///< The state.
};

/// @brief A seeded image of 600 × 520 (three by three tiles, the last ones partial, the corner one left absent):
/// blocks of colour, some translucent, on the active layer.
/// @param document The document, 600 × 520.
void paint(Document& document) {
	const std::uint64_t pixels = document.activeLayer()->pixels;
	Seeded random(20261130u);
	document.begin("Paint");
	for(int block = 0; block < 24; ++block) {
		const int left = random.below(520), top = random.below(440);
		const int right = left + 8 + random.below(80), bottom = top + 8 + random.below(80);
		const Pixel colour{static_cast<float>(random.below(256)) / 255.0f,
		                   static_cast<float>(random.below(256)) / 255.0f,
		                   static_cast<float>(random.below(256)) / 255.0f,
		                   block % 4 == 0 ? 0.4f + static_cast<float>(random.below(50)) / 100.0f : 1.0f};
		for(int y = top; y < std::min(bottom, 520); ++y)
			for(int x = left; x < std::min(right, 600); ++x) {
				if(x >= 512 && y >= 512) continue; // the corner tile stays absent
				document.editTile(pixels, x / tileSize, y / tileSize).setPixel(x % tileSize, y % tileSize, colour);
			}
	}
	document.commit();
}

/// @brief Adds bytes to an FNV-1a hash.
/// @param hash The hash, changed.
/// @param bytes The bytes.
void mix(std::uint64_t& hash, std::span<const std::uint8_t> bytes) {
	for(const std::uint8_t byte : bytes) hash = (hash ^ byte) * 1099511628211u;
}

/// @brief An FNV-1a hash of an image: each tile's bytes in order, an absent tile as a marker.
/// @param image The image.
/// @return The hash.
std::uint64_t hashOf(const Image& image) {
	std::uint64_t hash = 14695981039346656037u;
	for(int row = 0; row < image.rows(); ++row)
		for(int column = 0; column < image.columns(); ++column) {
			const auto tile = image.tile({0, column, row});
			static constexpr std::array<std::uint8_t, 6> absent{'a', 'b', 's', 'e', 'n', 't'};
			if(tile) mix(hash, tile->bytes());
			else mix(hash, absent);
		}
	return hash;
}

/// @brief The hash of the active layer after a filter on a freshly painted image.
/// @param format The image's format.
/// @param filter The filter.
/// @param selected Whether a soft selection is made first.
/// @return The hash.
std::uint64_t hashAfter(PixelFormat format, const Filter& filter, bool selected) {
	Document document(600, 520, {}, format);
	paint(document);
	const std::uint64_t pixels = document.activeLayer()->pixels;
	if(selected) {
		select(document, "Marquee", ellipseCoverage(600, 520, {120.0f, 90.0f}, {470.0f, 400.0f}),
		       SelectionMode::replace);
		featherSelection(document, 9.0f);
	}
	applyFilter(document, pixels, filter);
	return hashOf(*document.image(pixels));
}

/// @brief A filter of a kind with some settings.
/// @param kind The kind.
/// @param radius The blur's radius.
/// @param amount The amount.
/// @return The filter.
Filter filterOf(FilterKind kind, float radius, float amount) {
	Filter filter;
	filter.kind = kind;
	filter.radius = radius;
	filter.amount = amount;
	filter.threshold = 3;
	filter.angle = 33.0f;
	filter.distance = 14.0f;
	filter.seed = 7;
	return filter;
}

/// @brief One filter and the hashes it must give.
struct Expected {
	std::string name;          ///< What it is.
	Filter filter;             ///< The filter.
	bool selected = false;     ///< Whether a soft selection is made first.
	std::uint64_t eight = 0;   ///< The hash in 8 bits.
	std::uint64_t sixteen = 0; ///< The hash in 16-bit floats.
};

/// @brief Whether this build is where the hashes were recorded.
constexpr bool recordedHere =
#if defined(__APPLE__) && defined(__aarch64__) && defined(__clang__)
    true;
#else
    false;
#endif

} // namespace

TEST_CASE("imaging filters: every kind keeps its exact pixels") {
	Filter mono = filterOf(FilterKind::addNoise, 2.0f, 0.3f);
	mono.monochrome = true;
	const std::vector<Expected> expected{
	    {"gaussian", filterOf(FilterKind::gaussianBlur, 3.5f, 1.0f), false, 13893938540611050678u,
		 2520659872914781448u},
	    {"gaussian selected", filterOf(FilterKind::gaussianBlur, 3.5f, 1.0f), true, 785012677537657620u,
		 12146035781685548434u},
	    {"unsharp", filterOf(FilterKind::unsharpMask, 2.5f, 1.5f), false, 17745445331953079465u, 5529601884555174348u},
	    {"unsharp selected", filterOf(FilterKind::unsharpMask, 2.5f, 1.5f), true, 15759903158297748452u,
		 9340325056259410922u},
	    {"high pass", filterOf(FilterKind::highPass, 2.0f, 1.0f), false, 749761191145029155u, 7162107106138221892u},
	    {"noise", filterOf(FilterKind::addNoise, 2.0f, 0.3f), false, 11576196628165623593u, 5574125641797511645u},
	    {"noise monochrome", mono, true, 7802683919832515643u, 4576317431244569251u},
	    {"motion", filterOf(FilterKind::motionBlur, 2.0f, 1.0f), false, 9357785683418242362u, 4716373161152385593u},
	    {"motion selected", filterOf(FilterKind::motionBlur, 2.0f, 1.0f), true, 14477658584637021848u,
		 2630458324213136499u},
	};
	for(const Expected& each : expected) {
		INFO(each.name);
		const std::uint64_t eight = hashAfter(PixelFormat::rgba8, each.filter, each.selected);
		const std::uint64_t sixteen = hashAfter(PixelFormat::rgba16f, each.filter, each.selected);
		if constexpr(recordedHere) {
			CHECK(eight == each.eight);
			CHECK(sixteen == each.sixteen);
		} else MESSAGE(each.name, " ", eight, "u, ", sixteen, "u");
	}
}
