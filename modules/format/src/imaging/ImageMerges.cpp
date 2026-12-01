/// @file
/// @brief format::editing: the "image" step's merges: mergeDown, mergeVisible, flatten and deleteHidden, one undoable
/// step each; and the helpers of a layer structure the clipboard shares (ImageOperations.hpp).

#include "ImageOperations.hpp"

#include "affresco/imaging/Composite.hpp"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <vector>

namespace affresco::format::editing {

namespace {

using imaging::Pixel;
using imaging::tileSize;

/// @brief A colour laid under another, straight alpha.
/// @param top The colour on top.
/// @param under The one under it.
/// @return Both.
[[nodiscard]] Pixel over(const Pixel& top, const Pixel& under) noexcept {
	const float alpha = top.alpha + under.alpha * (1.0f - top.alpha);
	if(alpha <= 0.0f) return {};
	const float below = under.alpha * (1.0f - top.alpha);
	return {(top.red * top.alpha + under.red * below) / alpha, (top.green * top.alpha + under.green * below) / alpha,
	        (top.blue * top.alpha + under.blue * below) / alpha, alpha};
}

} // namespace

std::vector<std::uint64_t>& siblingsOf(imaging::Structure& structure, std::uint64_t parent) {
	return parent == 0 ? structure.root : structure.layers.at(parent).children;
}

std::uint64_t placeLayer(imaging::Structure& structure, const std::string& name, std::shared_ptr<imaging::Image> pixels,
                         std::uint64_t parent, std::size_t index) {
	imaging::Layer layer;
	layer.name = name;
	layer.pixels = structure.nextId++;
	structure.images.emplace(layer.pixels, std::move(pixels));
	layer.id = structure.nextId++;
	layer.parent = parent;
	auto& list = siblingsOf(structure, parent);
	list.insert(list.begin() + static_cast<std::ptrdiff_t>(std::min(index, list.size())), layer.id);
	structure.active = layer.id;
	const std::uint64_t id = layer.id;
	structure.layers.emplace(id, std::move(layer));
	return id;
}

std::shared_ptr<imaging::Image> flattened(const imaging::Document& document, const imaging::Structure& structure,
                                          const std::optional<Pixel>& under) {
	imaging::Document alone(document.width(), document.height(), document.limits(), document.format());
	alone.changeStructure("", [&](imaging::Structure& changed) { changed = structure; });
	imaging::Compositor compositor(alone);
	auto made =
	    std::make_shared<imaging::Image>(document.width(), document.height(), document.format(), document.limits());
	std::vector<Pixel> pixels(imaging::tilePixels);
	for(int row = 0; row < made->rows(); ++row)
		for(int column = 0; column < made->columns(); ++column) {
			compositor.composite({0, column, row}, pixels);
			if(under)
				for(Pixel& pixel : pixels) pixel = over(pixel, *under);
			if(std::ranges::all_of(pixels, [](const Pixel& pixel) { return pixel.alpha <= 0.0f; })) continue;
			imaging::Tile& tile = made->writableTile(column, row);
			for(int y = 0; y < tileSize; ++y)
				for(int x = 0; x < tileSize; ++x)
					tile.setPixel(x, y, pixels[static_cast<std::size_t>(y) * tileSize + static_cast<std::size_t>(x)]);
		}
	return made;
}

namespace {

/// @brief Takes a layer (a group with its layers) and its images out of a structure.
/// @param structure The structure.
/// @param id The layer.
void removeLayer(imaging::Structure& structure, std::uint64_t id) {
	const std::function<void(std::uint64_t)> erase = [&](std::uint64_t at) {
		const imaging::Layer layer = structure.layers.at(at);
		for(const std::uint64_t child : layer.children) erase(child);
		if(layer.pixels != 0) structure.images.erase(layer.pixels);
		if(layer.mask != 0) structure.images.erase(layer.mask);
		structure.layers.erase(at);
	};
	auto& list = siblingsOf(structure, structure.layers.at(id).parent);
	list.erase(std::ranges::find(list, id));
	erase(id);
}

/// @brief Refuses a layer locked against every change.
/// @param layer The layer.
/// @throws DocumentError If it is.
void checkUnlocked(const imaging::Layer& layer) {
	if(layer.locks.all) throw DocumentError("The layer \"" + layer.name + "\" is locked");
}

/// @brief mergeDown: merges a layer into the pixel layer below it, which keeps its settings and mask.
/// @param image The image.
/// @param with id (the active layer by default).
/// @throws DocumentError If there is no pixel layer below, or either is locked.
void mergeDown(ImageDocument& image, const json& with, Window* /*window*/) {
	settle(image);
	imaging::Document& document = image.canvas->document();
	const std::uint64_t id = layerOf(image, with);
	imaging::Structure alone = document.structure();
	const imaging::Layer above = alone.layers.at(id);
	const auto& list = siblingsOf(alone, above.parent);
	const auto place = std::ranges::find(list, id);
	if(place == list.begin()) throw DocumentError("There is no layer below to merge into");
	const imaging::Layer below = alone.layers.at(*(place - 1));
	if(below.kind != imaging::LayerKind::pixel) throw DocumentError("A layer merges down into a pixel layer");
	checkUnlocked(above);
	if(const auto why = document.paintable(below.pixels)) throw DocumentError(*why);
	// The two on their own, the one below as it is before its settings: those stay on the merged layer
	alone.root = {below.id, above.id};
	imaging::Layer& base = alone.layers.at(below.id);
	base.parent = 0;
	base.visible = true;
	base.opacity = 1.0f;
	base.blend = imaging::BlendMode::normal;
	base.maskEnabled = false;
	base.clipped = false;
	alone.layers.at(above.id).parent = 0;
	auto merged = flattened(document, alone, std::nullopt);
	document.changeStructure("Merge Down", [&](imaging::Structure& changed) {
		removeLayer(changed, id);
		changed.images[below.pixels] = merged;
		changed.active = below.id;
	});
}

/// @brief mergeVisible: merges every visible layer into one, where the top one was; hidden layers stay.
/// @param image The image.
/// @throws DocumentError If nothing is visible, or a visible layer is locked.
void mergeVisible(ImageDocument& image, const json& /*with*/, Window* /*window*/) {
	settle(image);
	imaging::Document& document = image.canvas->document();
	const imaging::Structure& structure = document.structure();
	std::vector<std::uint64_t> shown;
	std::size_t hiddenBelow = 0, place = 0;
	for(const std::uint64_t id : structure.root) {
		const imaging::Layer& layer = structure.layers.at(id);
		if(!layer.visible) {
			++hiddenBelow;
			continue;
		}
		checkUnlocked(layer);
		shown.push_back(id);
		place = hiddenBelow;
	}
	if(shown.empty()) throw DocumentError("No layer is visible");
	auto merged = flattened(document, structure, std::nullopt);
	document.changeStructure("Merge Visible", [&](imaging::Structure& changed) {
		for(const std::uint64_t id : shown) removeLayer(changed, id);
		placeLayer(changed, "Merged", merged, 0, place);
	});
}

/// @brief flatten: merges every visible layer into one, Background, and discards the hidden ones.
/// @param image The image.
/// @param with background (a colour laid under everything; none keeps the transparency).
/// @throws DocumentError If the colour isn't one.
void flatten(ImageDocument& image, const json& with, Window* /*window*/) {
	settle(image);
	imaging::Document& document = image.canvas->document();
	std::optional<Pixel> under;
	if(const std::string text = textOf(with, "background"); !text.empty()) {
		under = colorOf(text);
		if(!under) throw DocumentError("Not a colour");
	}
	auto merged = flattened(document, document.structure(), under);
	document.changeStructure("Flatten Image", [&](imaging::Structure& changed) {
		while(!changed.root.empty()) removeLayer(changed, changed.root.back());
		placeLayer(changed, "Background", merged, 0, 0);
	});
}

/// @brief deleteHidden: deletes every hidden layer (a hidden group with its layers).
/// @param image The image.
/// @throws DocumentError If one is locked.
void deleteHidden(ImageDocument& image, const json& /*with*/, Window* /*window*/) {
	settle(image);
	imaging::Document& document = image.canvas->document();
	const imaging::Structure& structure = document.structure();
	std::vector<std::uint64_t> hidden;
	const std::function<void(const std::vector<std::uint64_t>&)> visit = [&](const std::vector<std::uint64_t>& list) {
		for(const std::uint64_t id : list) {
			const imaging::Layer& layer = structure.layers.at(id);
			if(!layer.visible) {
				checkUnlocked(layer);
				hidden.push_back(id);
			} else {
				visit(layer.children);
			}
		}
	};
	visit(structure.root);
	if(hidden.empty()) return;
	document.changeStructure("Delete Hidden Layers", [&](imaging::Structure& changed) {
		for(const std::uint64_t id : hidden) removeLayer(changed, id);
		if(!changed.layers.contains(changed.active)) changed.active = changed.root.empty() ? 0 : changed.root.back();
	});
}

} // namespace

std::vector<ImageOperation> mergeOperations() {
	return {
	    {"mergeDown", {"id"}, "Merges a layer into the pixel layer below it.", mergeDown},
	    {"mergeVisible", {}, "Merges the visible layers into one.", mergeVisible},
	    {"flatten", {"background"}, "Merges every visible layer into one and discards the hidden ones.", flatten},
	    {"deleteHidden", {}, "Deletes the hidden layers.", deleteHidden},
	};
}

} // namespace affresco::format::editing
