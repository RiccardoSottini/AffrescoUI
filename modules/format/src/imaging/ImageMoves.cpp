/// @file
/// @brief format::editing: the two edits that move pixels about, moving a layer and cropping, tile by tile.

#include "ImageDocuments.hpp"

#include "affresco/imaging/Shapes.hpp"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <utility>

namespace affresco::format::editing {

namespace {

/// @brief Where a tile lands in another image, and that image's size in tiles.
struct Placement {
	int left = 0;    ///< Where the tile's left edge lands, in the other image.
	int top = 0;     ///< Where its top edge lands.
	int columns = 0; ///< The other image's columns.
	int rows = 0;    ///< The other image's rows.
};

/// @brief A rectangle of an image, in pixels.
struct Area {
	int left = 0;   ///< Its left edge.
	int top = 0;    ///< Its top edge.
	int width = 0;  ///< Its width.
	int height = 0; ///< Its height.
};

/// @brief Copies a tile's pixels, placed at an offset, onto the tiles of another image they land on.
/// @param tile The source tile.
/// @param placement Where it lands, and the other image's size in tiles.
/// @param destinationOf The other image's tile to write at a column and row (of the same format).
void copyPlaced(const imaging::Tile& tile, const Placement& placement,
                const std::function<imaging::Tile&(int, int)>& destinationOf) {
	constexpr int side = imaging::tileSize;
	const auto pixelBytes = imaging::bytesPerPixel(tile.format());
	const int left = placement.left, top = placement.top;
	const int lastColumn = std::min(placement.columns - 1, (left + side - 1) / side);
	const int lastRow = std::min(placement.rows - 1, (top + side - 1) / side);
	for(int row = std::max(0, top / side); row <= lastRow; ++row)
		for(int column = std::max(0, left / side); column <= lastColumn; ++column) {
			const int originX = column * side, originY = row * side;
			const int fromX = std::max(left, originX), toX = std::min(left + side, originX + side);
			const int fromY = std::max(top, originY), toY = std::min(top + side, originY + side);
			if(fromX >= toX || fromY >= toY) continue;
			const auto source = tile.bytes();
			const auto destination = destinationOf(column, row).bytes();
			const auto length = static_cast<std::size_t>(toX - fromX) * pixelBytes;
			for(int y = fromY; y < toY; ++y) {
				const auto from = static_cast<std::size_t>((y - top) * side + (fromX - left)) * pixelBytes;
				const auto to = static_cast<std::size_t>((y - originY) * side + (fromX - originX)) * pixelBytes;
				std::copy_n(source.begin() + static_cast<std::ptrdiff_t>(from), length,
				            destination.begin() + static_cast<std::ptrdiff_t>(to));
			}
		}
}

/// @brief An image's tiles, the transparent ones (or a mask's white ones) left out.
/// @param image The image.
[[nodiscard]] std::map<std::pair<int, int>, std::shared_ptr<const imaging::Tile>> tilesOf(const imaging::Image& image) {
	std::map<std::pair<int, int>, std::shared_ptr<const imaging::Tile>> tiles;
	for(int row = 0; row < image.rows(); ++row)
		for(int column = 0; column < image.columns(); ++column)
			if(auto tile = image.tile({0, column, row})) tiles.emplace(std::pair{column, row}, std::move(tile));
	return tiles;
}

/// @brief A part of an image as a new image; a mask's absent tiles stay absent (white).
/// @param image The image.
/// @param part The part, inside the image.
/// @param limits The limits.
[[nodiscard]] std::shared_ptr<imaging::Image> cropImage(const imaging::Image& image, const Area& part,
                                                        const imaging::Limits& limits) {
	auto copy = std::make_shared<imaging::Image>(part.width, part.height, image.format(), limits);
	const bool mask = image.format() == imaging::PixelFormat::mask8;
	std::map<std::pair<int, int>, bool> started;
	const auto destinationOf = [&](int column, int row) -> imaging::Tile& {
		if(mask && !started[{column, row}])
			copy->setTile(column, row, imaging::Tile::filled(imaging::PixelFormat::mask8, {1.0f, 1.0f, 1.0f, 1.0f}));
		started[{column, row}] = true;
		return copy->writableTile(column, row);
	};
	for(const auto& [place, tile] : tilesOf(image))
		copyPlaced(*tile,
		           {place.first * imaging::tileSize - part.left, place.second * imaging::tileSize - part.top,
		            copy->columns(), copy->rows()},
		           destinationOf);
	return copy;
}

} // namespace

void moveActiveLayer(imaging::Document& document, int dx, int dy) {
	if(dx == 0 && dy == 0) return;
	const imaging::Layer* layer = document.activeLayer();
	if(layer == nullptr || layer->kind != imaging::LayerKind::pixel)
		throw DocumentError("Choose a pixel layer to move");
	if(layer->locks.position || layer->locks.all) throw DocumentError("The layer's position is locked");
	const std::uint64_t target = layer->pixels;
	const imaging::Image& image = *document.image(target);
	const auto before = tilesOf(image);
	const int columns = image.columns(), rows = image.rows();
	if(layer->content.kind != imaging::ContentKind::none) { // its content moves with its pixels, as one step
		auto moved = std::make_shared<imaging::Image>(image.width(), image.height(), image.format(), image.limits());
		for(const auto& [place, tile] : before)
			copyPlaced(*tile,
			           {place.first * imaging::tileSize + dx, place.second * imaging::tileSize + dy, columns, rows},
			           [&](int column, int row) -> imaging::Tile& { return moved->writableTile(column, row); });
		document.setContent(layer->id, "Move",
		                    imaging::movedContent(layer->content, static_cast<float>(dx), static_cast<float>(dy)),
		                    std::move(moved));
		return;
	}
	const auto destinationOf = [&](int column, int row) -> imaging::Tile& {
		return document.editTile(target, column, row);
	};
	document.begin("Move");
	try {
		for(const auto& [place, tile] : before) document.replaceTile(target, place.first, place.second, nullptr);
		for(const auto& [place, tile] : before)
			copyPlaced(*tile,
			           {place.first * imaging::tileSize + dx, place.second * imaging::tileSize + dy, columns, rows},
			           destinationOf);
	} catch(...) {
		document.cancel();
		throw;
	}
	document.commit();
}

void crop(ImageDocument& image, int x, int y, int width, int height) {
	const imaging::Document& old = image.canvas->document();
	const int left = std::clamp(x, 0, old.width()), top = std::clamp(y, 0, old.height());
	width = std::min(width, old.width() - left);
	height = std::min(height, old.height() - top);
	if(width < 1 || height < 1) throw DocumentError("The crop is empty");
	auto cropped = std::make_unique<imaging::Document>(width, height, image.limits, old.format());
	imaging::Structure structure = old.structure();
	structure.selection = false;
	for(auto& [id, layerImage] : structure.images)
		layerImage = cropImage(*layerImage, {left, top, width, height}, image.limits);
	cropped->changeStructure("Crop", [&](imaging::Structure& replaced) { replaced = structure; });
	cropped->clearHistory();
	replaceDocument(image, std::move(cropped));
}

} // namespace affresco::format::editing
