#pragma once

/// @file
/// Color: an RGBA colour with hex parsing and formatting, and named colours.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace affresco {

/// An RGBA colour, each channel in [0, 1].
struct Color {
	float r = 0.0f; ///< Red.
	float g = 0.0f; ///< Green.
	float b = 0.0f; ///< Blue.
	float a = 1.0f; ///< Alpha: 0 is fully transparent.

	/// Makes an opaque colour from a hex literal.
	/// @param rgb 0xRRGGBB, e.g. `Color::hex(0x6767ff)`.
	/// @return The colour.
	[[nodiscard]] static constexpr Color hex(std::uint32_t rgb) noexcept {
		return {channel(rgb >> 16), channel(rgb >> 8), channel(rgb), 1.0f};
	}

	/// Parses a hex colour.
	/// @param text "#rgb", "#rrggbb" or "#rrggbbaa"; the '#' is optional.
	/// @return The colour, or std::nullopt if malformed.
	[[nodiscard]] static std::optional<Color> parseHex(std::string_view text);

	/// Formats the colour.
	/// @return "#rrggbb", or "#rrggbbaa" when not fully opaque.
	[[nodiscard]] std::string toHex() const;

	/// Converts to 8-bit channels, rounded (what an 8-bit framebuffer stores).
	/// @return {r, g, b, a}, each clamped to [0, 255].
	[[nodiscard]] std::array<std::uint8_t, 4> toBytes() const noexcept;

	/// The same colour with another opacity.
	/// @param alpha 0 (transparent) to 1 (opaque).
	/// @return The colour.
	[[nodiscard]] constexpr Color withAlpha(float alpha) const noexcept { return {r, g, b, alpha}; }

	/// Blends two colours, for example for transitions.
	/// @param from The colour at 0.
	/// @param to The colour at 1.
	/// @param t How far along, 0 to 1.
	/// @return The blend.
	[[nodiscard]] static constexpr Color mix(Color from, Color to, float t) noexcept {
		return {from.r + (to.r - from.r) * t, from.g + (to.g - from.g) * t, from.b + (to.b - from.b) * t,
		        from.a + (to.a - from.a) * t};
	}

	/// Equal when every member is equal.
	constexpr bool operator==(const Color&) const noexcept = default;

private:
	/// Converts the low byte of a value to a channel.
	/// @param value Holds the channel in its low 8 bits.
	/// @return The channel, in [0, 1].
	static constexpr float channel(std::uint32_t value) noexcept { return static_cast<float>(value & 0xffu) / 255.0f; }
};

/// Named colours.
namespace colors {

inline constexpr Color black{0.0f, 0.0f, 0.0f, 1.0f};                ///< `#000000`.
inline constexpr Color white{1.0f, 1.0f, 1.0f, 1.0f};                ///< `#ffffff`.
inline constexpr Color red{1.0f, 0.0f, 0.0f, 1.0f};                  ///< `#ff0000`.
inline constexpr Color green{0.0f, 1.0f, 0.0f, 1.0f};                ///< `#00ff00`.
inline constexpr Color blue{0.0f, 0.0f, 1.0f, 1.0f};                 ///< `#0000ff`.
inline constexpr Color transparent{0.0f, 0.0f, 0.0f, 0.0f};          ///< Draws nothing.
inline constexpr Color panel{0.941176f, 0.941176f, 0.941176f, 1.0f}; ///< Default panel background.
inline constexpr Color accent = Color::hex(0x4f46e5); ///< Default for what is on or filled: a toggle, a slider's fill.
inline constexpr Color idle = Color::hex(0xd1d5db);   ///< Default off toggle.
inline constexpr Color track = Color::hex(0xe5e7eb);  ///< Default empty part of a slider.
inline constexpr Color muted = Color::hex(0x9ca3af);  ///< Default placeholder text and scroll bars.

} // namespace colors

namespace detail {

/// Reads a hex digit.
/// @param c The character.
/// @return Its value, or -1.
[[nodiscard]] constexpr int hexDigit(char c) noexcept {
	if(c >= '0' && c <= '9') return c - '0';
	if(c >= 'a' && c <= 'f') return c - 'a' + 10;
	if(c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

/// Converts a channel to 8 bits, rounding: 0.941176 must become 0xf0, not 0xef.
/// @param channel In [0, 1]; clamped.
/// @return In [0, 255].
[[nodiscard]] inline std::uint8_t toByte(float channel) noexcept {
	return static_cast<std::uint8_t>(std::lround(std::clamp(channel, 0.0f, 1.0f) * 255.0f));
}

} // namespace detail

inline std::optional<Color> Color::parseHex(std::string_view text) {
	if(text.starts_with('#')) text.remove_prefix(1);
	if(text.size() != 3 && text.size() != 6 && text.size() != 8) return std::nullopt;

	std::array<int, 8> digits{};
	for(std::size_t i = 0; i < text.size(); ++i) {
		digits[i] = detail::hexDigit(text[i]);
		if(digits[i] < 0) return std::nullopt;
	}

	const auto byte = [&](std::size_t index) {
		const int value = text.size() == 3 ? digits[index] * 17 : digits[index * 2] * 16 + digits[index * 2 + 1];
		return static_cast<float>(value) / 255.0f;
	};

	return Color{byte(0), byte(1), byte(2), text.size() == 8 ? byte(3) : 1.0f};
}

inline std::array<std::uint8_t, 4> Color::toBytes() const noexcept {
	return {detail::toByte(r), detail::toByte(g), detail::toByte(b), detail::toByte(a)};
}

inline std::string Color::toHex() const {
	static constexpr std::string_view digits = "0123456789abcdef";

	std::string out = "#";
	const auto bytes = toBytes();
	const std::size_t channels = bytes[3] == 255 ? 3 : 4;
	for(std::size_t i = 0; i < channels; ++i) {
		out += digits[bytes[i] >> 4];
		out += digits[bytes[i] & 0x0f];
	}

	return out;
}

} // namespace affresco
