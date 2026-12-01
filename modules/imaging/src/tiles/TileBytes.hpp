#pragma once

/// @file
/// @brief A tile's bytes as pixels and back, per format, inline: the one place Tile::pixel(), Tile::setPixel() and
/// the loops that read or write many pixels at once (mips, the compositor) take their conversions from, so a fast
/// loop and the per-pixel call can't drift apart.

#include "affresco/imaging/Pixels.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace affresco::imaging::detail {

/// @brief Reads a little-endian 16-bit value.
/// @param bytes Where it is.
/// @return The value.
[[nodiscard]] inline std::uint16_t read16(const std::uint8_t* bytes) noexcept {
	return static_cast<std::uint16_t>(bytes[0] | (bytes[1] << 8));
}

/// @brief Writes a little-endian 16-bit value.
/// @param bytes Where.
/// @param value The value.
inline void write16(std::uint8_t* bytes, std::uint16_t value) noexcept {
	bytes[0] = static_cast<std::uint8_t>(value & 0xffu);
	bytes[1] = static_cast<std::uint8_t>(value >> 8);
}

/// @brief unitFromByte() of every byte, computed once at compile time (where the division rounds as it does at run
/// time), so a loop reads a byte's value instead of dividing by 255.
inline constexpr std::array<float, 256> unitsOfBytes = [] {
	std::array<float, 256> units{};
	for(std::size_t value = 0; value < units.size(); ++value)
		units[value] = unitFromByte(static_cast<std::uint8_t>(value));
	return units;
}();

/// @brief The pixel a format's bytes hold.
/// @tparam format The format.
/// @param at The pixel's first byte.
/// @return The pixel; a mask's value is in every channel.
template <PixelFormat format> [[nodiscard]] inline Pixel readPixel(const std::uint8_t* at) noexcept {
	if constexpr(format == PixelFormat::rgba8)
		return {unitsOfBytes[at[0]], unitsOfBytes[at[1]], unitsOfBytes[at[2]], unitsOfBytes[at[3]]};
	else if constexpr(format == PixelFormat::rgba16f)
		return {floatFromHalf(read16(at)), floatFromHalf(read16(at + 2)), floatFromHalf(read16(at + 4)),
		        floatFromHalf(read16(at + 6))};
	else {
		const float value = unitsOfBytes[at[0]];
		return {value, value, value, value};
	}
}

/// @brief Writes a pixel as a format's bytes: rgba8 and mask8 clamp it to 0 to 1, rgba16f clamps alpha.
/// @tparam format The format.
/// @param at The pixel's first byte.
/// @param pixel The pixel; a mask takes alpha.
template <PixelFormat format> inline void writePixel(std::uint8_t* at, const Pixel& pixel) noexcept {
	if constexpr(format == PixelFormat::rgba8) {
		at[0] = byteFromUnit(pixel.red);
		at[1] = byteFromUnit(pixel.green);
		at[2] = byteFromUnit(pixel.blue);
		at[3] = byteFromUnit(pixel.alpha);
	} else if constexpr(format == PixelFormat::rgba16f) {
		write16(at, halfFromFloat(pixel.red));
		write16(at + 2, halfFromFloat(pixel.green));
		write16(at + 4, halfFromFloat(pixel.blue));
		write16(at + 6, halfFromFloat(std::clamp(pixel.alpha, 0.0f, 1.0f)));
	} else at[0] = byteFromUnit(pixel.alpha);
}

/// @brief Calls a function with a format as a compile-time constant, so a loop over pixels can leave the format's
/// switch outside it.
/// @param format The format.
/// @param function Called as function(std::integral_constant<PixelFormat, format>{}).
/// @return What it returns.
template <typename Function> decltype(auto) withFormat(PixelFormat format, Function&& function) {
	switch(format) {
	case PixelFormat::rgba16f:
		return std::forward<Function>(function)(std::integral_constant<PixelFormat, PixelFormat::rgba16f>{});
	case PixelFormat::mask8:
		return std::forward<Function>(function)(std::integral_constant<PixelFormat, PixelFormat::mask8>{});
	case PixelFormat::rgba8:
		break;
	}
	return std::forward<Function>(function)(std::integral_constant<PixelFormat, PixelFormat::rgba8>{});
}

} // namespace affresco::imaging::detail
