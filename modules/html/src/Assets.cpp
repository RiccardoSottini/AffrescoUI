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
	const auto width = static_cast<std::size_t>(picture.width()), height = static_cast<std::size_t>(picture.height());
	const std::vector<std::uint8_t> straight = straightPixels(picture);
	const std::span<const std::uint8_t> pixels = straight;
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

std::string fontAddress(std::span<const unsigned char> file, std::span<const std::uint32_t> characters) {
	return "data:font/ttf;base64," + base64(fontSubset(file, characters));
}

std::string pictureAddress(const Bitmap& picture) { return "data:image/png;base64," + base64(pictureFile(picture)); }

} // namespace affresco::html
