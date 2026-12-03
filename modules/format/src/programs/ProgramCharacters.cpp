/// @file
/// @brief Whether a text shows to the person as it is (hiddenCharacter()): read strictly as UTF-8, with no character
/// that draws nothing or moves what is drawn around it, so a question can't show other than what runs.

#include "Programs.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace affresco::format {

namespace {

/// @brief Tells whether a character shows as itself: not a control character but a tab or a line break, and not one
/// that draws nothing or moves what is drawn around it (a format character: bidirectional controls, zero widths, line
/// and paragraph separators, tags, variation selectors), or that looks like a space but is a letter (the fillers).
/// @param c The character.
/// @return true if it does.
bool showsAsItself(char32_t c) noexcept {
	if(c < 0x20U) return c == U'\t' || c == U'\n';
	if(c < 0xA0U) return c < 0x7FU;
	constexpr std::array<std::pair<char32_t, char32_t>, 17> hidden{{{0xAD, 0xAD},
	                                                                {0x34F, 0x34F},
	                                                                {0x61C, 0x61C},
	                                                                {0x115F, 0x1160},
	                                                                {0x17B4, 0x17B5},
	                                                                {0x180B, 0x180F},
	                                                                {0x200B, 0x200F},
	                                                                {0x2028, 0x202E},
	                                                                {0x2060, 0x206F},
	                                                                {0x2800, 0x2800},
	                                                                {0x3164, 0x3164},
	                                                                {0xFE00, 0xFE0F},
	                                                                {0xFEFF, 0xFEFF},
	                                                                {0xFFA0, 0xFFA0},
	                                                                {0xFFF9, 0xFFFB},
	                                                                {0xE0000, 0xE007F},
	                                                                {0xE0100, 0xE01EF}}};
	return std::ranges::none_of(hidden, [c](const auto& range) { return c >= range.first && c <= range.second; });
}

/// @brief Reads the character a text has at a place, strictly: no overlong form, no surrogate, nothing past U+10FFFF.
/// @param text The text, UTF-8.
/// @param at Where the character starts.
/// @return It and how many bytes it takes; std::nullopt if it isn't UTF-8.
std::optional<std::pair<char32_t, std::size_t>> characterAt(std::string_view text, std::size_t at) {
	const auto lead = static_cast<unsigned char>(text[at]);
	const std::size_t length = lead < 0x80U ? 1 : lead >= 0xF0U ? 4 : lead >= 0xE0U ? 3 : 2;
	if((lead >= 0x80U && lead < 0xC2U) || lead > 0xF4U || at + length > text.size()) return std::nullopt;
	char32_t c = length == 1 ? lead : lead & (0xFFU >> (length + 1));
	for(std::size_t k = 1; k < length; ++k) {
		const auto next = static_cast<unsigned char>(text[at + k]);
		if((next & 0xC0U) != 0x80U) return std::nullopt;
		c = (c << 6U) | (next & 0x3FU);
	}
	constexpr std::array<char32_t, 5> least{0, 0, 0x80, 0x800, 0x10000};
	if(c < least.at(length) || c > 0x10FFFFU || (c >= 0xD800U && c <= 0xDFFFU)) return std::nullopt;
	return std::pair(c, length);
}

} // namespace

std::optional<std::string> hiddenCharacter(std::string_view text) {
	for(std::size_t i = 0; i < text.size();) {
		const std::optional<std::pair<char32_t, std::size_t>> read = characterAt(text, i);
		if(!read) return "the text isn't UTF-8, so it can't be shown as it is, and nothing ran";
		const auto [c, length] = *read;
		const bool lineEnd = c == U'\r' && i + 1 < text.size() && text[i + 1] == '\n';
		if(!lineEnd && !showsAsItself(c))
			return "the text holds a character that doesn't show (U+" +
			       std::format("{:04X}", static_cast<unsigned>(c)) +
			       "), so it can't be shown as it is, and nothing ran";
		i += length;
	}
	return std::nullopt;
}

} // namespace affresco::format
