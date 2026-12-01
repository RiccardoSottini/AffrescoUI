/// @file
/// @brief Image: copy-on-write tiles, the cache of loaded tiles and mips, and versions.

#include "affresco/imaging/Image.hpp"

#include "TileBytes.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>

namespace affresco::imaging {

namespace {

/// @brief Tiles needed to cover a length at a level.
/// @param length The length in pixels at level 0.
/// @param level The level.
/// @return At least 1.
[[nodiscard]] int tilesFor(int length, int level) noexcept {
	const int scaled = std::max(1, (length + (1 << level) - 1) >> level);
	return (scaled + tileSize - 1) / tileSize;
}

/// @brief The memory a cached tile takes.
/// @param tile The tile, or null.
[[nodiscard]] std::size_t bytesOf(const std::shared_ptr<const Tile>& tile) noexcept {
	return tile ? tile->memoryBytes() : sizeof(Tile);
}

/// @brief Half a tile's side: a child tile fills a quadrant of its mip.
constexpr int halfTile = tileSize / 2;

/// @brief One pixel of a mip: the alpha-weighted mean of the four pixels it covers (a mask's plain mean). Every
/// path that makes a mip computes its pixels here, in this order, so they agree to the bit.
/// @tparam format The child's format (and the mip's).
/// @param read Reads a child's pixel: read(x, y).
/// @param x The mip pixel's column within the child's quadrant.
/// @param y Its row.
/// @return The pixel.
template <PixelFormat format, typename Read> [[nodiscard]] Pixel averaged(const Read& read, int x, int y) noexcept {
	Pixel sum;
	float weight = 0.0f;
	for(int corner = 0; corner < 4; ++corner) {
		const Pixel pixel = read(x * 2 + (corner & 1), y * 2 + (corner >> 1));
		const float alpha = format == PixelFormat::mask8 ? 1.0f : pixel.alpha;
		sum = {sum.red + pixel.red * alpha, sum.green + pixel.green * alpha, sum.blue + pixel.blue * alpha,
		       sum.alpha + pixel.alpha};
		weight += alpha;
	}
	const float scale = weight > 0.0f ? 1.0f / weight : 0.0f;
	return {sum.red * scale, sum.green * scale, sum.blue * scale, sum.alpha * 0.25f};
}

/// @brief The byte offset of a pixel in a tile.
/// @tparam format The tile's format.
/// @param x Its column.
/// @param y Its row.
template <PixelFormat format> [[nodiscard]] constexpr std::size_t offsetOf(int x, int y) noexcept {
	return (static_cast<std::size_t>(y) * tileSize + static_cast<std::size_t>(x)) * bytesPerPixel(format);
}

/// @brief Downsamples a child into its quadrant of a mip of the same format, reading and writing its bytes directly.
/// @tparam format The format.
/// @param child The child.
/// @param tile The mip, changed.
/// @param left The quadrant's left column.
/// @param top Its top row.
template <PixelFormat format> void downsampleQuadrant(const Tile& child, Tile& tile, int left, int top) noexcept {
	const std::uint8_t* from = child.bytes().data();
	std::uint8_t* to = tile.bytes().data();
	const auto read = [from](int x, int y) { return detail::readPixel<format>(from + offsetOf<format>(x, y)); };
	for(int y = 0; y < halfTile; ++y)
		for(int x = 0; x < halfTile; ++x)
			detail::writePixel<format>(to + offsetOf<format>(left + x, top + y), averaged<format>(read, x, y));
}

/// @brief Fills a child's quadrant of a mip of the same format when every pixel of the child is the same: the one
/// pixel they all average to, computed once, its bytes copied over the quadrant.
/// @tparam format The format.
/// @param child The child, uniform.
/// @param tile The mip, changed.
/// @param left The quadrant's left column.
/// @param top Its top row.
template <PixelFormat format> void fillQuadrant(const Tile& child, Tile& tile, int left, int top) noexcept {
	const std::uint8_t* from = child.bytes().data();
	std::uint8_t* to = tile.bytes().data();
	const auto read = [from](int x, int y) { return detail::readPixel<format>(from + offsetOf<format>(x, y)); };
	std::uint8_t* first = to + offsetOf<format>(left, top);
	detail::writePixel<format>(first, averaged<format>(read, 0, 0));
	constexpr std::size_t size = bytesPerPixel(format);
	for(int y = 0; y < halfTile; ++y)
		for(int x = y == 0 ? 1 : 0; x < halfTile; ++x)
			std::memcpy(to + offsetOf<format>(left + x, top + y), first, size);
}

/// @brief Downsamples a child of another format than its mip's (only a caller of downsample() can give one), through
/// Tile::pixel() and Tile::setPixel(): the child's pixels read in its format, weighted as the mip's.
/// @param child The child.
/// @param format The mip's format.
/// @param tile The mip, changed.
/// @param left The quadrant's left column.
/// @param top Its top row.
void downsampleQuadrant(const Tile& child, PixelFormat format, Tile& tile, int left, int top) {
	const auto read = [&child](int x, int y) { return child.pixel(x, y); };
	detail::withFormat(format, [&](auto known) {
		for(int y = 0; y < halfTile; ++y)
			for(int x = 0; x < halfTile; ++x) tile.setPixel(left + x, top + y, averaged<known()>(read, x, y));
	});
}

} // namespace

Image::Image(int width, int height, PixelFormat format, const Limits& limits, std::shared_ptr<TileSource> source)
    : width_(width), height_(height), format_(format), limits_(limits), source_(std::move(source)) {
	if(width < 1 || height < 1 || width > limits.side || height > limits.side ||
	   static_cast<std::size_t>(width) * static_cast<std::size_t>(height) > limits.pixels)
		throw std::invalid_argument("imaging: an image of " + std::to_string(width) + " by " + std::to_string(height) +
		                            " is beyond the limits (" + std::to_string(limits.side) + " a side, " +
		                            std::to_string(limits.pixels) + " pixels)");
	while(std::max(width_, height_) > (tileSize << (levels_ - 1))) ++levels_;
}

int Image::columns(int level) const noexcept { return tilesFor(width_, level); }

int Image::rows(int level) const noexcept { return tilesFor(height_, level); }

bool Image::contains(const TileKey& key) const noexcept {
	return key.level >= 0 && key.level < levels_ && key.column >= 0 && key.row >= 0 &&
	       key.column < columns(key.level) && key.row < rows(key.level);
}

std::shared_ptr<const Tile> Image::tile(const TileKey& key) const {
	if(!contains(key)) return nullptr;
	if(key.level == 0)
		if(const auto found = written_.find(key); found != written_.end()) return found->second.tile;
	return loadOrMake(key);
}

std::shared_ptr<const Tile> Image::loadOrMake(const TileKey& key) const {
	if(const auto found = cache_.find(key); found != cache_.end()) {
		recency_.splice(recency_.begin(), recency_, found->second.position);
		return found->second.tile;
	}
	std::shared_ptr<const Tile> made;
	const bool fromSource =
	    source_ && (key.level == 0 || (source_->providesLevel(key.level) && !mipVersions_.contains(key)));
	if(fromSource) {
		made = source_->load(key);
		if(made && made->format() != format_) throw std::runtime_error("imaging: a tile source gave another format");
	} else if(key.level > 0) made = makeMip(key);
	else return nullptr; // never written, no source: transparent, nothing to cache
	remember(key, made);
	return made;
}

std::shared_ptr<const Tile> Image::makeMip(const TileKey& key) const {
	std::array<std::shared_ptr<const Tile>, 4> children;
	for(int index = 0; index < 4; ++index)
		children[static_cast<std::size_t>(index)] =
		    tile({key.level - 1, key.column * 2 + (index & 1), key.row * 2 + (index >> 1)});
	return downsample(children, format_);
}

void Image::remember(const TileKey& key, std::shared_ptr<const Tile> tile) const {
	cachedBytes_ += bytesOf(tile);
	recency_.push_front(key);
	cache_[key] = Cached{std::move(tile), recency_.begin()};
	while(cachedBytes_ > limits_.cacheBytes && recency_.size() > 1) forget(recency_.back());
}

void Image::forget(const TileKey& key) const {
	const auto found = cache_.find(key);
	if(found == cache_.end()) return;
	cachedBytes_ -= bytesOf(found->second.tile);
	recency_.erase(found->second.position);
	cache_.erase(found);
}

void Image::check(int column, int row) const {
	if(!contains({0, column, row}))
		throw std::out_of_range("imaging: tile " + std::to_string(column) + ", " + std::to_string(row) +
		                        " is outside the image");
}

std::uint64_t Image::touched(int column, int row) {
	for(int level = 1; level < levels_; ++level) {
		const TileKey mip{level, column >> level, row >> level};
		forget(mip);
		mipVersions_[mip] = ++serial_;
	}
	return ++serial_;
}

Tile& Image::writableTile(int column, int row) {
	check(column, row);
	const TileKey key{0, column, row};
	auto found = written_.find(key);
	if(found == written_.end()) {
		const std::shared_ptr<const Tile> current = loadOrMake(key);
		forget(key);
		found = written_.emplace(key, Written{current ? std::make_shared<Tile>(*current) : nullptr, 0}).first;
	}
	Written& written = found->second;
	if(!written.tile) written.tile = std::make_shared<Tile>(format_);
	else if(written.tile.use_count() > 1) written.tile = std::make_shared<Tile>(*written.tile); // shared: copy on write
	written.version = touched(column, row);
	return *written.tile;
}

void Image::setTile(int column, int row, std::shared_ptr<const Tile> tile) {
	check(column, row);
	if(tile && tile->format() != format_) throw std::invalid_argument("imaging: a tile of another format");
	const TileKey key{0, column, row};
	forget(key);
	// Writing copies a shared tile first (writableTile), so holding it as writable is safe
	written_[key] = Written{std::const_pointer_cast<Tile>(std::move(tile)), touched(column, row)};
}

std::uint64_t Image::version(const TileKey& key) const noexcept {
	if(key.level == 0) {
		const auto found = written_.find(key);
		return found != written_.end() ? found->second.version : 0;
	}
	const auto found = mipVersions_.find(key);
	return found != mipVersions_.end() ? found->second : 0;
}

Pixel Image::pixel(int x, int y) const {
	if(x < 0 || y < 0 || x >= width_ || y >= height_) return {};
	const auto tile = this->tile({0, x / tileSize, y / tileSize});
	return pixelOf(tile.get(), x % tileSize, y % tileSize);
}

void Image::setPixel(int x, int y, const Pixel& pixel) {
	if(x < 0 || y < 0 || x >= width_ || y >= height_) return;
	writableTile(x / tileSize, y / tileSize).setPixel(x % tileSize, y % tileSize, pixel);
}

std::vector<TileKey> Image::writtenTiles() const {
	std::vector<TileKey> keys;
	keys.reserve(written_.size());
	for(const auto& [key, written] : written_) keys.push_back(key);
	return keys;
}

// NOLINTNEXTLINE(bugprone-exception-escape): only the set's allocation can throw, which ends the program
std::size_t Image::memoryBytes() const noexcept {
	std::size_t bytes = cachedBytes_;
	// A tile shared by several places (a filled mask, a duplicate) counts once
	std::unordered_set<const Tile*> counted;
	for(const auto& [key, written] : written_)
		if(written.tile && counted.insert(written.tile.get()).second) bytes += written.tile->memoryBytes();
	return bytes;
}

std::shared_ptr<Tile> downsample(const std::array<std::shared_ptr<const Tile>, 4>& children, PixelFormat format) {
	if(!children[0] && !children[1] && !children[2] && !children[3]) return nullptr;
	auto tile = std::make_shared<Tile>(format);
	for(std::size_t index = 0; index < 4; ++index) {
		const Tile* child = children[index].get();
		if(child == nullptr) continue; // absent: its quadrant stays transparent
		const int left = static_cast<int>(index & 1) * halfTile, top = static_cast<int>(index >> 1) * halfTile;
		if(child->format() != format) {
			downsampleQuadrant(*child, format, *tile, left, top);
			continue;
		}
		detail::withFormat(format, [&](auto known) {
			if(child->uniform()) fillQuadrant<known()>(*child, *tile, left, top);
			else downsampleQuadrant<known()>(*child, *tile, left, top);
		});
	}
	return tile;
}

} // namespace affresco::imaging
