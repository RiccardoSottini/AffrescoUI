/// @file
/// @brief format::editing: an image sampled anew through a mapping (ImageSampling.hpp): a reader that keeps the tiles
/// it read, and the ways of sampling, chosen once a tile.

#include "ImageSampling.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <ranges>
#include <span>
#include <vector>

namespace affresco::format::editing {

namespace {

using imaging::Pixel;
using imaging::tileSize;

/// @brief What an image's absent tiles hold: transparent, or a layer mask's white (which reveals).
/// @param format The image's format.
/// @return The pixel.
[[nodiscard]] Pixel absentOf(imaging::PixelFormat format) noexcept {
	return format == imaging::PixelFormat::mask8 ? Pixel{1.0f, 1.0f, 1.0f, 1.0f} : Pixel{};
}

/// @brief Reads an image's pixels, keeping the last few tiles it read; outside the image, its absent pixel.
class Reader {
public:
	/// @brief A reader of an image, which must outlive it.
	/// @param image The image.
	/// @param absent Its absent pixel, when not its format's (the selection's is unselected, not white).
	/// @param decodes Whether the tiles kept are decoded whole, for a sampling that reads each pixel many times.
	Reader(const imaging::Image& image, std::optional<Pixel> absent, bool decodes)
	    : image_(image), absent_(absent.value_or(absentOf(image.format()))), decodes_(decodes) {}

	/// @brief One pixel.
	/// @param x Across.
	/// @param y Down.
	/// @return It.
	[[nodiscard]] Pixel at(int x, int y) {
		if(x < 0 || y < 0 || x >= image_.width() || y >= image_.height()) return absent_;
		const Kept& kept = tileAt(x / tileSize, y / tileSize);
		return pixelOf(kept, x % tileSize, y % tileSize);
	}

	/// @brief The colour at a continuous point, between the four nearest pixels.
	/// @param x Across.
	/// @param y Down.
	/// @return It, straight alpha.
	[[nodiscard]] Pixel between(double x, double y) {
		const double fromX = x - 0.5, fromY = y - 0.5;
		const double left = std::floor(fromX), top = std::floor(fromY);
		const double across = fromX - left, down = fromY - top;
		const std::array<Pixel, 4> four = fourAt(static_cast<int>(left), static_cast<int>(top));
		if(std::ranges::all_of(four, [](const Pixel& pixel) { return pixel.alpha == 0.0f; })) return {};
		if(four[1] == four[0] && four[2] == four[0] && four[3] == four[0] && weighsToItself(four[0]))
			return {four[0].red + 0.0f, four[0].green + 0.0f, four[0].blue + 0.0f, four[0].alpha};
		std::array<double, 4> sum{};
		const auto add = [&](const Pixel& pixel, double weight) {
			const double covered = pixel.alpha * weight;
			sum[0] += pixel.red * covered;
			sum[1] += pixel.green * covered;
			sum[2] += pixel.blue * covered;
			sum[3] += covered;
		};
		add(four[0], (1.0 - across) * (1.0 - down));
		add(four[1], across * (1.0 - down));
		add(four[2], (1.0 - across) * down);
		add(four[3], across * down);
		if(sum[3] <= 0.0) return {};
		return {static_cast<float>(sum[0] / sum[3]), static_cast<float>(sum[1] / sum[3]),
		        static_cast<float>(sum[2] / sum[3]), static_cast<float>(std::min(sum[3], 1.0))};
	}

private:
	/// @brief Whether the weighted mean of four copies of a pixel is the pixel, so between() can give it unweighed.
	/// The sums are of terms of one sign, each within a few doubles' rounding of the exact one, so their quotient
	/// is the channel within far less than half a float's step, and rounds back to it; so does the coverage, under 1
	/// (or capped at it). A zero comes out +0, as the sums of ±0 do; an infinite channel times a zero weight would
	/// be NaN, so it is left to the sums.
	/// @param pixel The pixel.
	/// @return Whether it is.
	[[nodiscard]] static bool weighsToItself(const Pixel& pixel) noexcept {
		return pixel.alpha > 0.0f && pixel.alpha <= 1.0f && std::isfinite(pixel.red) && std::isfinite(pixel.green) &&
		       std::isfinite(pixel.blue);
	}

	/// @brief A tile kept.
	struct Kept {
		int column = -1;                           ///< Its column.
		int row = -1;                              ///< Its row.
		std::shared_ptr<const imaging::Tile> tile; ///< It, or null when absent.
		std::vector<Pixel> pixels;                 ///< Its pixels as Tile::pixel() reads them, row by row, if decoded.
		std::uint64_t used = 0;                    ///< When it was read last.
	};

	/// @brief The tiles kept: the few a tile of a turned image reads from.
	static constexpr std::size_t keptTiles = 8;

	/// @brief A tile of the image, from the ones kept when it is one of them, otherwise in place of the one read
	/// longest ago.
	/// @param column Its column, within the image.
	/// @param row Its row, within the image.
	/// @return It, kept.
	[[nodiscard]] const Kept& tileAt(int column, int row) {
		++clock_;
		if(kept_[last_].column == column && kept_[last_].row == row) {
			kept_[last_].used = clock_;
			return kept_[last_];
		}
		std::size_t oldest = 0;
		for(std::size_t index = 0; index < keptTiles; ++index) {
			if(kept_[index].column == column && kept_[index].row == row) {
				last_ = index;
				kept_[index].used = clock_;
				return kept_[index];
			}
			if(kept_[index].used < kept_[oldest].used) oldest = index;
		}
		Kept& replaced = kept_[oldest];
		replaced.column = column;
		replaced.row = row;
		replaced.tile = image_.tile({0, column, row});
		replaced.used = clock_;
		if(decodes_ && replaced.tile) {
			replaced.pixels.resize(imaging::tilePixels);
			for(int y = 0; y < tileSize; ++y)
				for(int x = 0; x < tileSize; ++x)
					replaced.pixels[static_cast<std::size_t>(y) * tileSize + static_cast<std::size_t>(x)] =
					    replaced.tile->pixel(x, y);
		}
		last_ = oldest;
		return replaced;
	}

	/// @brief A pixel of a tile kept.
	/// @param kept The tile.
	/// @param x Across, within it.
	/// @param y Down, within it.
	/// @return The pixel, or the absent one when the tile is absent.
	[[nodiscard]] Pixel pixelOf(const Kept& kept, int x, int y) const noexcept {
		if(!kept.tile) return absent_;
		return decodes_ ? kept.pixels[static_cast<std::size_t>(y) * tileSize + static_cast<std::size_t>(x)]
		                : kept.tile->pixel(x, y);
	}

	/// @brief The pixels at (column, row), one to the right, one below, and one below and right, as at() reads them;
	/// from one tile at once when all four are inside it.
	/// @param column The first's column.
	/// @param row Its row.
	/// @return The four.
	[[nodiscard]] std::array<Pixel, 4> fourAt(int column, int row) {
		if(column < 0 || row < 0 || column + 1 >= image_.width() || row + 1 >= image_.height() ||
		   column % tileSize == tileSize - 1 || row % tileSize == tileSize - 1)
			return {at(column, row), at(column + 1, row), at(column, row + 1), at(column + 1, row + 1)};
		const Kept& kept = tileAt(column / tileSize, row / tileSize);
		const int x = column % tileSize, y = row % tileSize;
		return {pixelOf(kept, x, y), pixelOf(kept, x + 1, y), pixelOf(kept, x, y + 1), pixelOf(kept, x + 1, y + 1)};
	}

	const imaging::Image& image_;        ///< The image.
	Pixel absent_;                       ///< Outside it, and its absent tiles.
	bool decodes_;                       ///< Whether the tiles kept are decoded whole.
	std::array<Kept, keptTiles> kept_{}; ///< The tiles read last.
	std::size_t last_ = 0;               ///< The one read last.
	std::uint64_t clock_ = 0;            ///< Counts the reads, to find the tile read longest ago.
};

/// @brief Whether an image has a present tile under a rectangle of its pixels (one pixel more each side).
/// @param image The image.
/// @param left Its left edge.
/// @param top Its top edge.
/// @param right Its right edge.
/// @param bottom Its bottom edge.
/// @return Whether one is present.
[[nodiscard]] bool touches(const imaging::Image& image, double left, double top, double right, double bottom) {
	const auto columnOf = [&](double x) {
		return static_cast<int>(std::clamp(std::floor(x / tileSize), -1.0, static_cast<double>(image.columns())));
	};
	const auto rowOf = [&](double y) {
		return static_cast<int>(std::clamp(std::floor(y / tileSize), -1.0, static_cast<double>(image.rows())));
	};
	for(int row = std::max(0, rowOf(top - 1.0)); row <= std::min(image.rows() - 1, rowOf(bottom + 1.0)); ++row)
		for(int column = std::max(0, columnOf(left - 1.0));
		    column <= std::min(image.columns() - 1, columnOf(right + 1.0)); ++column)
			if(image.tile({0, column, row})) return true;
	return false;
}

/// @brief A new image's pixels sampled from an old one, the way of sampling chosen once a tile.
class Resampler {
public:
	/// @brief A resampler of an image, which must outlive it.
	/// @param source The old image.
	/// @param sampling How it is sampled.
	/// @param absentPixel Its absent pixel, when not its format's.
	Resampler(const imaging::Image& source, const Sampling& sampling, std::optional<Pixel> absentPixel)
	    : reader_(source, absentPixel, sampling.smooth), mapping_(sampling.mapping),
	      samples_(std::clamp(sampling.samples, 1, mostSamples)), smooth_(sampling.smooth) {
		for(int across = 0; across < samples_; ++across)
			offsets_[static_cast<std::size_t>(across)] = (across + 0.5) / samples_;
	}

	/// @brief Samples a tile of the new image.
	/// @param column The tile's column.
	/// @param row Its row.
	/// @param width The new image's width.
	/// @param height Its height.
	/// @param absent The new image's absent pixel (past its edges, too).
	/// @param pixels tilePixels pixels, filled.
	/// @return Whether every pixel is the absent one.
	bool tile(int column, int row, int width, int height, const Pixel& absent, std::span<Pixel> pixels) {
		if(samples_ == 1 && !smooth_) return fill<&Resampler::nearest>(column, row, width, height, absent, pixels);
		if(smooth_) return fill<&Resampler::mean<true>>(column, row, width, height, absent, pixels);
		return fill<&Resampler::mean<false>>(column, row, width, height, absent, pixels);
	}

private:
	/// @brief Fills a tile's pixels through one way of sampling.
	/// @tparam sample The way: (x, y) to the pixel there.
	/// @param column The tile's column.
	/// @param row Its row.
	/// @param width The new image's width.
	/// @param height Its height.
	/// @param absent The new image's absent pixel.
	/// @param pixels tilePixels pixels, filled.
	/// @return Whether every pixel is the absent one.
	template <Pixel (Resampler::*sample)(double, double)>
	bool fill(int column, int row, int width, int height, const Pixel& absent, std::span<Pixel> pixels) {
		bool plain = true;
		for(int y = 0; y < tileSize; ++y)
			for(int x = 0; x < tileSize; ++x) {
				const int atX = column * tileSize + x, atY = row * tileSize + y;
				const Pixel pixel = atX < width && atY < height ? (this->*sample)(atX, atY) : absent;
				pixels[static_cast<std::size_t>(y) * tileSize + static_cast<std::size_t>(x)] = pixel;
				plain = plain && pixel == absent;
			}
		return plain;
	}

	/// @brief The nearest pixel to a pixel's centre.
	/// @param x Across, in the new image.
	/// @param y Down.
	/// @return The pixel.
	[[nodiscard]] Pixel nearest(double x, double y) {
		const auto [fromX, fromY] = mapping_(x + 0.5, y + 0.5);
		return reader_.at(static_cast<int>(std::floor(std::clamp(fromX, -farthest, farthest))),
		                  static_cast<int>(std::floor(std::clamp(fromY, -farthest, farthest))));
	}

	/// @brief The alpha-weighted mean of samples by samples points across a pixel.
	/// @tparam smooth Each point between pixels, or the nearest.
	/// @param x Across, in the new image.
	/// @param y Down.
	/// @return The mean, straight alpha.
	template <bool smooth> [[nodiscard]] Pixel mean(double x, double y) {
		std::array<double, 4> sum{};
		for(int down = 0; down < samples_; ++down)
			for(int across = 0; across < samples_; ++across) {
				const auto [fromX, fromY] = mapping_(x + offsets_[static_cast<std::size_t>(across)],
				                                     y + offsets_[static_cast<std::size_t>(down)]);
				const double clampedX = std::clamp(fromX, -farthest, farthest),
				             clampedY = std::clamp(fromY, -farthest, farthest);
				const Pixel pixel =
				    smooth ? reader_.between(clampedX, clampedY)
					       : reader_.at(static_cast<int>(std::floor(clampedX)), static_cast<int>(std::floor(clampedY)));
				sum[0] += static_cast<double>(pixel.red) * pixel.alpha;
				sum[1] += static_cast<double>(pixel.green) * pixel.alpha;
				sum[2] += static_cast<double>(pixel.blue) * pixel.alpha;
				sum[3] += pixel.alpha;
			}
		if(sum[3] <= 0.0) return {};
		return {static_cast<float>(sum[0] / sum[3]), static_cast<float>(sum[1] / sum[3]),
		        static_cast<float>(sum[2] / sum[3]), static_cast<float>(sum[3] / (samples_ * samples_))};
	}

	Reader reader_;                             ///< Reads the old image.
	Mapping mapping_;                           ///< Where each pixel comes from.
	int samples_;                               ///< Samples per axis.
	bool smooth_;                               ///< Between pixels, or the nearest.
	std::array<double, mostSamples> offsets_{}; ///< Where each sample is within a pixel, along either axis.
};

/// @brief Whether the old image has a present tile under a tile of the new one: the rectangle its corners map to.
/// @param source The old image.
/// @param mapping Where the new image's points come from.
/// @param column The new tile's column.
/// @param row Its row.
/// @return Whether one is present.
[[nodiscard]] bool underTile(const imaging::Image& source, const Mapping& mapping, int column, int row) {
	const double left = column * tileSize, top = row * tileSize;
	const std::array<std::pair<double, double>, 4> corners{mapping(left, top), mapping(left + tileSize, top),
	                                                       mapping(left, top + tileSize),
	                                                       mapping(left + tileSize, top + tileSize)};
	const auto [lowX, highX] = std::ranges::minmax(corners | std::views::keys);
	const auto [lowY, highY] = std::ranges::minmax(corners | std::views::values);
	return touches(source, lowX, lowY, highX, highY);
}

} // namespace

[[nodiscard]] std::shared_ptr<imaging::Image> remapped(const imaging::Image& source, int width, int height,
                                                       imaging::PixelFormat format, const Sampling& sampling,
                                                       const imaging::Limits& limits,
                                                       std::optional<Pixel> absentPixel) {
	auto made = std::make_shared<imaging::Image>(width, height, format, limits);
	Resampler resampler(source, sampling, absentPixel);
	const Pixel absent = absentPixel.value_or(absentOf(format)),
	            outside = absentPixel.value_or(absentOf(source.format()));
	std::vector<Pixel> pixels(imaging::tilePixels);
	for(int row = 0; row < made->rows(); ++row)
		for(int column = 0; column < made->columns(); ++column) {
			// None of the old image present under the tile: it is the absent pixel
			if(outside == absent && !underTile(source, sampling.mapping, column, row)) continue;
			if(resampler.tile(column, row, width, height, absent, pixels)) continue;
			imaging::Tile& tile = made->writableTile(column, row);
			for(int y = 0; y < tileSize; ++y)
				for(int x = 0; x < tileSize; ++x)
					tile.setPixel(x, y, pixels[static_cast<std::size_t>(y) * tileSize + static_cast<std::size_t>(x)]);
		}
	return made;
}

} // namespace affresco::format::editing
