/// @file
/// html: base64, fonts cut down with HarfBuzz's subsetter, and pictures as PNG files whose data is stored as it is.

#include "affresco/html/Assets.hpp"

#include "Assets.hpp"

#include "affresco/render/Bitmap.hpp"

#include <hb-subset.h>
#include <hb.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace affresco::html {

namespace {

/// Frees a HarfBuzz object.
/// @tparam free What does.
template <auto free> struct Freed {
	/// Frees it.
	/// @param object The object.
	template <typename Object> void operator()(Object* object) const noexcept { free(object); }
};
using Blob = std::unique_ptr<hb_blob_t, Freed<hb_blob_destroy>>;                  ///< Bytes of HarfBuzz's.
using Face = std::unique_ptr<hb_face_t, Freed<hb_face_destroy>>;                  ///< A font file.
using Input = std::unique_ptr<hb_subset_input_t, Freed<hb_subset_input_destroy>>; ///< What a subset keeps.

/// Appends a number's 4 bytes, the largest first.
/// @param out Where they go.
/// @param value The number.
void appendNumber(std::vector<unsigned char>& out, std::uint32_t value) {
	for(const unsigned shift : {24U, 16U, 8U, 0U}) out.push_back(static_cast<unsigned char>(value >> shift & 0xFFU));
}

/// The check a PNG chunk ends with (CRC-32).
/// @param bytes The chunk's name and data.
/// @return It.
std::uint32_t chunkCheck(std::span<const unsigned char> bytes) {
	static const std::array<std::uint32_t, 256> table = [] {
		std::array<std::uint32_t, 256> made{};
		for(std::uint32_t i = 0; i < made.size(); ++i) {
			std::uint32_t value = i;
			for(int bit = 0; bit < 8; ++bit) value = (value & 1U) != 0 ? 0xEDB88320U ^ value >> 1U : value >> 1U;
			made[i] = value;
		}
		return made;
	}();
	std::uint32_t check = 0xFFFFFFFFU;
	for(const unsigned char byte : bytes) check = table[(check ^ byte) & 0xFFU] ^ check >> 8U;
	return check ^ 0xFFFFFFFFU;
}

/// Appends a PNG chunk.
/// @param out The file.
/// @param name Its name.
/// @param data Its data.
void appendChunk(std::vector<unsigned char>& out, std::string_view name, std::span<const unsigned char> data) {
	appendNumber(out, static_cast<std::uint32_t>(data.size()));
	const std::size_t start = out.size();
	out.insert(out.end(), name.begin(), name.end());
	out.insert(out.end(), data.begin(), data.end());
	appendNumber(out, chunkCheck(std::span(out).subspan(start)));
}

/// Bytes as a zlib stream of stored blocks: nothing here compresses.
/// @param bytes The bytes.
/// @return The stream.
std::vector<unsigned char> stored(std::span<const unsigned char> bytes) {
	constexpr std::size_t block = 65535;
	std::vector<unsigned char> out{0x78, 0x01};
	out.reserve(bytes.size() + bytes.size() / block * 5 + 16);
	std::uint32_t low = 1, high = 0; // Adler-32
	for(const unsigned char byte : bytes) {
		low = (low + byte) % 65521U;
		high = (high + low) % 65521U;
	}
	for(std::size_t at = 0; at < bytes.size() || at == 0; at += block) {
		const std::span<const unsigned char> part = bytes.subspan(at, std::min(block, bytes.size() - at));
		const auto size = static_cast<unsigned>(part.size());
		out.push_back(at + block >= bytes.size() ? 1 : 0);
		for(const unsigned value : {size, size >> 8U, ~size, ~size >> 8U})
			out.push_back(static_cast<unsigned char>(value & 0xFFU));
		out.insert(out.end(), part.begin(), part.end());
	}
	appendNumber(out, high << 16U | low);
	return out;
}

/// The mean of a rectangle of a picture's pixels.
/// @param from The picture's pixels, premultiplied.
/// @param wide How many are in a row.
/// @param columns The rectangle's first column, and the one after its last.
/// @param rows Its first row, and the one after its last.
/// @return The mean, not premultiplied: its colour is over what is seen of each pixel.
std::array<std::uint8_t, 4> meanOf(std::span<const std::uint8_t> from, std::size_t wide,
                                   std::pair<std::size_t, std::size_t> columns,
                                   std::pair<std::size_t, std::size_t> rows) {
	std::array<std::size_t, 4> sums{};
	for(std::size_t row = rows.first; row < rows.second; ++row)
		for(std::size_t at = (row * wide + columns.first) * 4; at < (row * wide + columns.second) * 4; ++at)
			sums[at % 4] += from[at];
	const std::size_t count = (rows.second - rows.first) * (columns.second - columns.first), alpha = sums[3];
	const auto channel = [&](std::size_t which) {
		return static_cast<std::uint8_t>(alpha == 0 ? 0U : std::min<std::size_t>(sums[which] * 255U / alpha, 255U));
	};
	return {channel(0), channel(1), channel(2), static_cast<std::uint8_t>(alpha / count)};
}

/// A picture made smaller: each pixel is the mean of those it stands for.
/// @param picture The picture.
/// @param across How many pixels wide, at most the picture's.
/// @param down How many tall.
/// @return Its pixels, not premultiplied.
std::vector<std::uint8_t> shrunk(const Bitmap& picture, int across, int down) {
	const std::span<const std::uint8_t> from = picture.pixels();
	const auto wide = static_cast<std::size_t>(picture.width()), tall = static_cast<std::size_t>(picture.height());
	const auto width = static_cast<std::size_t>(across), height = static_cast<std::size_t>(down);
	std::vector<std::uint8_t> to(width * height * 4);
	for(std::size_t y = 0; y < height; ++y)
		for(std::size_t x = 0; x < width; ++x) {
			const std::size_t top = y * tall / height, bottom = std::max((y + 1) * tall / height, top + 1);
			const std::size_t left = x * wide / width, right = std::max((x + 1) * wide / width, left + 1);
			const std::array<std::uint8_t, 4> pixel = meanOf(from, wide, {left, right}, {top, bottom});
			std::ranges::copy(pixel, to.begin() + static_cast<std::ptrdiff_t>((y * width + x) * 4));
		}
	return to;
}

/// Writes pixels as a PNG.
/// @param pixels Red, green, blue and alpha of each, not premultiplied, top row first.
/// @param across How many in a row.
/// @param down How many rows.
/// @return The file.
std::string png(std::span<const std::uint8_t> pixels, int across, int down) {
	const auto width = static_cast<std::size_t>(across), height = static_cast<std::size_t>(down);
	std::vector<unsigned char> rows;
	rows.reserve((width * 4 + 1) * height);
	for(std::size_t y = 0; y < height; ++y) {
		rows.push_back(0); // no filter
		const auto row = pixels.subspan(y * width * 4, width * 4);
		rows.insert(rows.end(), row.begin(), row.end());
	}
	std::vector<unsigned char> out{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
	std::vector<unsigned char> header;
	appendNumber(header, static_cast<std::uint32_t>(width));
	appendNumber(header, static_cast<std::uint32_t>(height));
	constexpr std::array<unsigned char, 5> depth{8, 6, 0, 0, 0}; // 8 bits a channel, with alpha
	header.insert(header.end(), depth.begin(), depth.end());
	appendChunk(out, "IHDR", header);
	appendChunk(out, "IDAT", stored(rows));
	appendChunk(out, "IEND", {});
	return {out.begin(), out.end()};
}

} // namespace

std::string base64(std::string_view bytes) {
	constexpr std::string_view digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	const auto byte = [bytes](std::size_t at) { return static_cast<unsigned>(static_cast<unsigned char>(bytes[at])); };
	std::string out;
	out.reserve((bytes.size() + 2) / 3 * 4);
	for(std::size_t at = 0; at < bytes.size(); at += 3) {
		const std::size_t left = bytes.size() - at;
		const unsigned group = byte(at) << 16U | (left > 1 ? byte(at + 1) << 8U : 0U) | (left > 2 ? byte(at + 2) : 0U);
		out += digits[group >> 18U & 63U];
		out += digits[group >> 12U & 63U];
		out += left > 1 ? digits[group >> 6U & 63U] : '=';
		out += left > 2 ? digits[group & 63U] : '=';
	}
	return out;
}

std::string fontSubset(std::span<const unsigned char> file, std::span<const std::uint32_t> characters) {
	const Blob blob(hb_blob_create(reinterpret_cast<const char*>(file.data()), static_cast<unsigned>(file.size()),
	                               HB_MEMORY_MODE_READONLY, nullptr, nullptr));
	const Face face(hb_face_create(blob.get(), 0));
	const Input input(hb_subset_input_create_or_fail());
	if(input) {
		hb_set_t* keep = hb_subset_input_unicode_set(input.get());
		for(const std::uint32_t character : characters) hb_set_add(keep, character);
		if(const Face cut(hb_subset_or_fail(face.get(), input.get())); cut) {
			const Blob made(hb_face_reference_blob(cut.get()));
			unsigned size = 0;
			const char* data = hb_blob_get_data(made.get(), &size);
			return {data, size};
		}
	}
	return {reinterpret_cast<const char*>(file.data()), file.size()};
}

std::vector<std::uint8_t> straightPixels(const Bitmap& picture) {
	std::vector<std::uint8_t> pixels(picture.pixels().begin(), picture.pixels().end());
	for(std::size_t at = 0; at + 3 < pixels.size(); at += 4) {
		const unsigned alpha = pixels[at + 3];
		if(alpha == 0 || alpha == 255) continue;
		for(std::size_t channel = at; channel < at + 3; ++channel)
			pixels[channel] = static_cast<std::uint8_t>(std::min((pixels[channel] * 255U + alpha / 2U) / alpha, 255U));
	}
	return pixels;
}

std::string pictureFile(const Bitmap& picture) {
	return png(straightPixels(picture), picture.width(), picture.height());
}

std::string fontAddress(std::span<const unsigned char> file, std::span<const std::uint32_t> characters) {
	return "data:font/ttf;base64," + base64(fontSubset(file, characters));
}

std::string pictureAddress(const Bitmap& picture, int width, int height) {
	const bool smaller = width > 0 && height > 0 && (width < picture.width() || height < picture.height());
	const int across = smaller ? std::min(width, picture.width()) : picture.width();
	const int down = smaller ? std::min(height, picture.height()) : picture.height();
	const std::string file = smaller ? png(shrunk(picture, across, down), across, down) : pictureFile(picture);
	return "data:image/png;base64," + base64(file);
}

} // namespace affresco::html
