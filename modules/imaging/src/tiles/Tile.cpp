/// @file
/// @brief Tile: reading and writing its pixels in each format.

#include "affresco/imaging/Tile.hpp"

#include "TileBytes.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>

namespace affresco::imaging {

namespace {

/// @brief The byte offset of a pixel.
/// @param x Its column.
/// @param y Its row.
/// @param format The format.
/// @return The offset.
[[nodiscard]] std::size_t offsetOf(int x, int y, PixelFormat format) noexcept {
	return (static_cast<std::size_t>(y) * tileSize + static_cast<std::size_t>(x)) * bytesPerPixel(format);
}

} // namespace

Tile::Tile(PixelFormat format) : format_(format), bytes_(tilePixels * bytesPerPixel(format), 0) {}

Tile::Tile(PixelFormat format, std::vector<std::uint8_t> bytes) : format_(format), bytes_(std::move(bytes)) {
	if(bytes_.size() != tilePixels * bytesPerPixel(format))
		throw std::invalid_argument("imaging: a tile of this format has " +
		                            std::to_string(tilePixels * bytesPerPixel(format)) + " bytes, not " +
		                            std::to_string(bytes_.size()));
}

std::shared_ptr<Tile> Tile::filled(PixelFormat format, const Pixel& pixel) {
	auto tile = std::make_shared<Tile>(format);
	tile->setPixel(0, 0, pixel);
	const std::size_t size = bytesPerPixel(format);
	std::uint8_t* bytes = tile->bytes_.data();
	for(std::size_t offset = size; offset < tile->bytes_.size(); offset += size)
		std::memcpy(bytes + offset, bytes, size);
	return tile;
}

Pixel Tile::pixel(int x, int y) const noexcept {
	const std::uint8_t* at = bytes_.data() + offsetOf(x, y, format_);
	switch(format_) {
	case PixelFormat::rgba8:
		return detail::readPixel<PixelFormat::rgba8>(at);
	case PixelFormat::rgba16f:
		return detail::readPixel<PixelFormat::rgba16f>(at);
	case PixelFormat::mask8:
		return detail::readPixel<PixelFormat::mask8>(at);
	}
	return {};
}

void Tile::setPixel(int x, int y, const Pixel& pixel) noexcept {
	std::uint8_t* at = bytes_.data() + offsetOf(x, y, format_);
	switch(format_) {
	case PixelFormat::rgba8:
		return detail::writePixel<PixelFormat::rgba8>(at, pixel);
	case PixelFormat::rgba16f:
		return detail::writePixel<PixelFormat::rgba16f>(at, pixel);
	case PixelFormat::mask8:
		return detail::writePixel<PixelFormat::mask8>(at, pixel);
	}
}

std::optional<Pixel> Tile::uniform() const noexcept {
	// Every pixel equals the first exactly when every pixel equals the one before it: one compare of the bytes with
	// themselves a pixel later answers both (memcmp reads, so the overlap is fine)
	const std::size_t size = bytesPerPixel(format_);
	const std::uint8_t* bytes = bytes_.data();
	if(std::memcmp(bytes + size, bytes, bytes_.size() - size) != 0) return std::nullopt;
	return pixel(0, 0);
}

bool Tile::empty() const noexcept {
	return std::ranges::all_of(bytes_, [](std::uint8_t byte) { return byte == 0; });
}

std::shared_ptr<Tile> convertTile(const Tile& tile, PixelFormat format) {
	auto converted = std::make_shared<Tile>(format);
	for(int y = 0; y < tileSize; ++y)
		for(int x = 0; x < tileSize; ++x) {
			Pixel pixel = tile.pixel(x, y);
			if(tile.format() == PixelFormat::mask8) pixel = {1.0f, 1.0f, 1.0f, pixel.alpha};
			converted->setPixel(x, y, pixel);
		}
	return converted;
}

} // namespace affresco::imaging
