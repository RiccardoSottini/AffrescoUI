/// @file
/// @brief The "image" step's resampling operations keep their exact pixels: transformLayer, imageSize, rotateCanvas
/// and transformSelection on a painted image (seeded strokes and fills, a mask, a soft selection), in 8 bits and in
/// 16-bit floats, each pinned by a hash of every resulting tile's bytes. The hashes were recorded on the code before
/// its sampling was made faster, so any change in a single byte shows here. They hold where they were recorded (clang
/// on 64-bit Arm Apple systems): another compiler may fuse a multiply and an add differently, and another system's
/// trigonometry may round differently, so elsewhere each operation runs and only its hash is shown.

#include "ImageOperations.hpp"

#include <affresco/core/Json.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using affresco::json;
namespace editing = affresco::format::editing;
namespace imaging = affresco::imaging;

namespace {

/// @brief Runs an operation on an image.
/// @param image The image.
/// @param name The operation.
/// @param with Its arguments.
void run(editing::ImageDocument& image, std::string_view name, const json& with = json::object()) {
	const editing::ImageOperation* operation = editing::findImageOperation(name);
	REQUIRE_MESSAGE(operation != nullptr, name);
	operation->run(image, with, nullptr);
}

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

/// @brief A colour as "#rrggbb".
/// @param random The generator.
/// @return It.
std::string colourOf(Seeded& random) {
	static constexpr std::string_view digits = "0123456789abcdef";
	std::string colour = "#";
	for(int digit = 0; digit < 6; ++digit) colour += digits[static_cast<std::size_t>(random.below(16))];
	return colour;
}

/// @brief A painted image of 600 × 520 (three by three tiles, the last ones partial): a layer "Ink" over the white
/// background, filled through soft and hard selections, crossed by brush strokes, and given a mask painted soft.
/// @param store The store.
/// @param sixteen Whether the image is turned to 16-bit floats first.
/// @return The image, its "Ink" layer active and nothing selected.
editing::ImageDocument& painted(editing::ImageDocuments& store, bool sixteen) {
	const json entry = {{"width", 600},
	                    {"height", 520},
	                    {"tools", {{"brush", {{"gesture", "paint"}, {"size", 30}, {"hardness", 60}}}}}};
	editing::ImageDocument& image = store.image("picture", entry, "images.picture");
	if(sixteen) run(image, "convertFormat", {{"format", "rgba16f"}});
	run(image, "addLayer", {{"name", "Ink"}});
	Seeded random(20261130u);
	for(int fill = 0; fill < 6; ++fill) {
		const int x = random.below(520), y = random.below(440);
		run(image, "select",
		    {{"kind", fill % 2 == 0 ? "ellipse" : "rectangle"},
		     {"from", {{"x", x}, {"y", y}}},
		     {"to", {{"x", x + 40 + random.below(200)}, {"y", y + 30 + random.below(160)}}}});
		if(fill % 3 == 0) run(image, "feather", {{"radius", 6}});
		run(image, "fillSelection", {{"color", colourOf(random)}});
	}
	run(image, "select", {{"kind", "none"}});
	for(int stroke = 0; stroke < 5; ++stroke) {
		run(image, "setOptions", {{"foreground", colourOf(random)}});
		const int x = random.below(560), y = random.below(500);
		json points = json::array({{{"phase", "press"}, {"x", x}, {"y", y}}});
		for(int step = 1; step <= 12; ++step)
			points.push_back({{"phase", "move"}, {"x", x + step * 23 - 140}, {"y", y + random.below(41) - 20}});
		points.push_back({{"phase", "release"}, {"x", x + 160}, {"y", y}});
		run(image, "pointer", {{"points", points}});
	}
	run(image, "addMask");
	run(image, "select", {{"kind", "ellipse"}, {"from", {{"x", 100}, {"y", 80}}}, {"to", {{"x", 300}, {"y", 400}}}});
	run(image, "feather", {{"radius", 10}});
	run(image, "fillSelection", {{"color", "#000000"}, {"mask", true}});
	run(image, "select", {{"kind", "none"}});
	return image;
}

/// @brief Adds bytes to an FNV-1a hash.
/// @param hash The hash, changed.
/// @param bytes The bytes.
void mix(std::uint64_t& hash, std::span<const std::uint8_t> bytes) {
	for(const std::uint8_t byte : bytes) hash = (hash ^ byte) * 1099511628211u;
}

/// @brief An FNV-1a hash of every image of the document (layers, masks and the selection, by id), each tile's bytes
/// in order, an absent tile as a marker.
/// @param image The image.
/// @return The hash.
std::uint64_t hashOf(const editing::ImageDocument& image) {
	const imaging::Document& document = image.canvas->document();
	std::vector<std::uint64_t> ids;
	for(const auto& [id, layerImage] : document.structure().images) ids.push_back(id);
	std::ranges::sort(ids);
	std::uint64_t hash = 14695981039346656037u;
	const auto add = [&](const imaging::Image& added) {
		const std::uint8_t format = static_cast<std::uint8_t>(added.format());
		mix(hash, std::span(&format, 1));
		for(int row = 0; row < added.rows(); ++row)
			for(int column = 0; column < added.columns(); ++column) {
				const auto tile = added.tile({0, column, row});
				static constexpr std::array<std::uint8_t, 6> absent{'a', 'b', 's', 'e', 'n', 't'};
				if(tile) mix(hash, tile->bytes());
				else mix(hash, absent);
			}
	};
	for(const std::uint64_t id : ids) add(*document.image(id));
	add(document.selection());
	return hash;
}

/// @brief The hash after an operation on a freshly painted image.
/// @param sixteen Whether the image is in 16-bit floats.
/// @param name The operation.
/// @param with Its arguments.
/// @param selected Whether a soft selection is made first.
/// @return The hash.
std::uint64_t hashAfter(bool sixteen, std::string_view name, const json& with, bool selected = false) {
	editing::ImageDocuments store;
	editing::ImageDocument& image = painted(store, sixteen);
	if(selected) {
		run(image, "select",
		    {{"kind", "ellipse"}, {"from", {{"x", 150}, {"y", 120}}}, {"to", {{"x", 480}, {"y", 360}}}});
		run(image, "feather", {{"radius", 8}});
	}
	run(image, name, with);
	return hashOf(image);
}

/// @brief One operation and the hash it must give, in each format.
struct Expected {
	std::string_view name;     ///< The operation.
	json with;                 ///< Its arguments.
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

TEST_CASE("format: transforms keep their exact pixels") {
	const std::vector<Expected> expected{
	    {"transformLayer",
		 {{"scaleX", 80}, {"scaleY", 80}, {"angle", 33}},
		 false,
		 17205043394691331094u,
		 1122438624727044699u},
	    {"transformLayer", {{"scaleX", 250}, {"scaleY", 250}}, false, 7104774694642223451u, 10329050379110822373u},
	    {"transformLayer", {{"scaleX", -100}, {"x", 17}, {"y", -9}}, false, 3639634621180690581u, 6392729427621393473u},
	    {"imageSize", {{"width", 222}, {"height", 192}}, false, 4499845050036383570u, 1597809526582001702u},
	    {"imageSize", {{"width", 960}, {"height", 832}}, false, 12808342230963919762u, 10307377098759638330u},
	    {"rotateCanvas", {{"angle", 90}}, false, 15296294164505931895u, 13821405615245062433u},
	    {"rotateCanvas", {{"angle", 180}}, false, 3076371260839845900u, 4053518308305272422u},
	    {"transformSelection",
		 {{"scaleX", 70}, {"scaleY", 130}, {"angle", -21}, {"x", 12}},
		 true,
		 1055759049985766039u,
		 12986250244019887749u},
	};
	for(const Expected& each : expected) {
		INFO(each.name, " ", each.with.dump());
		const std::uint64_t eight = hashAfter(false, each.name, each.with, each.selected);
		const std::uint64_t sixteen = hashAfter(true, each.name, each.with, each.selected);
		if constexpr(recordedHere) {
			CHECK(eight == each.eight);
			CHECK(sixteen == each.sixteen);
		} else MESSAGE(each.name, " ", each.with.dump(), " ", eight, "u, ", sixteen, "u");
	}
}
