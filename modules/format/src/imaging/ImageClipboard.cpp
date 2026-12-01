/// @file
/// @brief format::editing: the "image" step's clipboard: copy, cut, paste and clear, of the selection's pixels (all of
/// them without one).

#include "ImageOperations.hpp"
#include "ImageSampling.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <vector>

namespace affresco::format::editing {

namespace {

using imaging::Pixel;
using imaging::tileSize;

/// @brief How much of a tile the document's selection takes.
struct Chosen {
	bool any = false;                            ///< Whether it takes any of it.
	std::shared_ptr<const imaging::Tile> partly; ///< The selection's tile when it takes only part, otherwise null.
};

/// @brief How much of a tile the document's selection takes: all of it without a selection or under a fully selected
/// tile, none under an absent one, otherwise part.
/// @param document The document.
/// @param column The tile's column.
/// @param row Its row.
/// @return How much.
[[nodiscard]] Chosen chosenOf(const imaging::Document& document, int column, int row) {
	if(!document.hasSelection()) return {true, nullptr};
	auto chosen = document.selection().tile({0, column, row});
	if(!chosen) return {false, nullptr};
	const auto uniform = chosen->uniform();
	if(uniform && uniform->alpha >= 1.0f) return {true, nullptr};
	return {true, std::move(chosen)};
}

/// @brief An image's pixels inside the document's selection (all of them without one), as a new image.
/// @param document The document.
/// @param source The image, the document's size.
/// @return The new image.
[[nodiscard]] std::shared_ptr<imaging::Image> selectedOf(const imaging::Document& document,
                                                         const imaging::Image& source) {
	auto made = std::make_shared<imaging::Image>(source.width(), source.height(), source.format(), document.limits());
	for(int row = 0; row < source.rows(); ++row)
		for(int column = 0; column < source.columns(); ++column) {
			auto tile = source.tile({0, column, row});
			if(!tile) continue;
			const Chosen chosen = chosenOf(document, column, row);
			if(!chosen.any) continue;
			if(!chosen.partly) {
				made->setTile(column, row, std::move(tile));
				continue;
			}
			imaging::Tile& written = made->writableTile(column, row);
			for(int y = 0; y < tileSize; ++y)
				for(int x = 0; x < tileSize; ++x) {
					Pixel pixel = tile->pixel(x, y);
					pixel.alpha *= chosen.partly->pixel(x, y).alpha;
					written.setPixel(x, y, pixel);
				}
		}
	return made;
}

/// @brief The active layer's pixels, when it is a pixel layer that can be painted.
/// @param document The document.
/// @return Their image's id.
/// @throws DocumentError Otherwise.
[[nodiscard]] std::uint64_t activePixels(const imaging::Document& document) {
	const imaging::Layer* layer = document.activeLayer();
	if(layer == nullptr || layer->kind != imaging::LayerKind::pixel) throw DocumentError("Choose a pixel layer");
	return layer->pixels;
}

/// @brief Clears the active layer's pixels inside the selection (all of them without one), as one step.
/// @param document The document.
/// @param name The step's name.
/// @throws DocumentError If the layer can't be painted.
void clearSelected(imaging::Document& document, const std::string& name) {
	const std::uint64_t target = activePixels(document);
	if(const auto why = document.paintable(target)) throw DocumentError(*why);
	const imaging::Image& pixels = *document.image(target);
	document.begin(name);
	try {
		for(int row = 0; row < pixels.rows(); ++row)
			for(int column = 0; column < pixels.columns(); ++column) {
				if(!pixels.tile({0, column, row})) continue;
				const Chosen chosen = chosenOf(document, column, row);
				if(!chosen.any) continue;
				if(!chosen.partly) {
					document.replaceTile(target, column, row, nullptr);
					continue;
				}
				imaging::Tile& tile = document.editTile(target, column, row);
				for(int y = 0; y < tileSize; ++y)
					for(int x = 0; x < tileSize; ++x) {
						Pixel pixel = tile.pixel(x, y);
						pixel.alpha *= 1.0f - chosen.partly->pixel(x, y).alpha;
						tile.setPixel(x, y, pixel);
					}
			}
	} catch(...) {
		document.cancel();
		throw;
	}
	document.commit();
}

/// @brief copy: keeps the selection's pixels (all without one) of the active layer, or of every layer, for paste.
/// @param image The image.
/// @param with merged (every visible layer as shown).
/// @throws DocumentError If the active layer isn't a pixel layer.
void copy(ImageDocument& image, const json& with, Window* /*window*/) {
	settle(image);
	const imaging::Document& document = image.canvas->document();
	if(flagOf(with, "merged", false))
		image.clipboard = selectedOf(document, *flattened(document, document.structure(), std::nullopt));
	else image.clipboard = selectedOf(document, *document.image(activePixels(document)));
}

/// @brief cut: copies, then clears what it copied, as one step.
/// @param image The image.
/// @param window Unused.
/// @throws DocumentError If the active layer isn't a pixel layer or can't be painted.
void cut(ImageDocument& image, const json& /*with*/, Window* window) {
	settle(image);
	if(const auto why = image.canvas->document().paintable(activePixels(image.canvas->document())))
		throw DocumentError(*why);
	copy(image, json::object(), window);
	clearSelected(image.canvas->document(), "Cut");
}

/// @brief paste: adds what copy or cut kept as a new layer above the active one: in its place when the image has the
/// size it had, otherwise centred.
/// @param image The image.
/// @param with name ("Pasted" by default).
/// @throws DocumentError If nothing was copied, or the name is too long.
void paste(ImageDocument& image, const json& with, Window* /*window*/) {
	settle(image);
	if(!image.clipboard) throw DocumentError("Nothing has been copied");
	imaging::Document& document = image.canvas->document();
	const imaging::Image& kept = *image.clipboard;
	const std::string name = nameOf(with, "name", "Pasted");
	std::shared_ptr<imaging::Image> pixels;
	if(kept.width() == document.width() && kept.height() == document.height() && kept.format() == document.format()) {
		pixels = std::make_shared<imaging::Image>(kept.width(), kept.height(), kept.format(), document.limits());
		for(int row = 0; row < kept.rows(); ++row)
			for(int column = 0; column < kept.columns(); ++column)
				if(auto tile = kept.tile({0, column, row})) pixels->setTile(column, row, std::move(tile));
	} else {
		const double left = std::floor((document.width() - kept.width()) / 2.0);
		const double top = std::floor((document.height() - kept.height()) / 2.0);
		pixels = remapped(kept, document.width(), document.height(), document.format(),
		                  {{1.0, 0.0, -left, 0.0, 1.0, -top}}, document.limits());
	}
	document.changeStructure("Paste", [&](imaging::Structure& changed) {
		std::uint64_t parent = 0;
		std::size_t index = changed.root.size();
		if(const auto active = changed.layers.find(changed.active); active != changed.layers.end()) {
			parent = active->second.parent;
			const auto& list = siblingsOf(changed, parent);
			index = static_cast<std::size_t>(std::ranges::find(list, changed.active) - list.begin()) + 1;
		}
		placeLayer(changed, name, pixels, parent, index);
	});
}

/// @brief clear: clears the selection's pixels (all without one) of the active layer.
/// @param image The image.
/// @throws DocumentError If the active layer isn't a pixel layer or can't be painted.
void clear(ImageDocument& image, const json& /*with*/, Window* /*window*/) {
	settle(image);
	clearSelected(image.canvas->document(), "Clear");
}

} // namespace

std::vector<ImageOperation> clipboardOperations() {
	return {
	    {"copy", {"merged"}, "Keeps the selection's pixels of the active layer, or of every layer, for paste.", copy},
	    {"cut", {}, "Copies the selection's pixels of the active layer and clears them.", cut},
	    {"paste", {"name"}, "Adds what was copied as a new layer above the active one.", paste},
	    {"clear", {}, "Clears the selection's pixels of the active layer.", clear},
	};
}

} // namespace affresco::format::editing
