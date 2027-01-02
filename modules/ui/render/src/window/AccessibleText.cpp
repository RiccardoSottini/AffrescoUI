/// @file
/// The texts of the accessibility tree (window/AccessibleText.hpp).

#include "window/AccessibleText.hpp"

#include "affresco/render/Accessibility.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace affresco::detail {

namespace {

constexpr std::size_t maxSpoken = 1024; ///< The longest name, in bytes: a screen reader reads one out whole.

/// Whether a byte continues a UTF-8 sequence.
/// @param byte The byte.
/// @return true for 0x80 to 0xBF.
bool continues(char byte) noexcept { return (static_cast<unsigned char>(byte) & 0xC0U) == 0x80U; }

/// Cuts a text at the start of a code point.
/// @param text The text.
/// @param most The most bytes left.
void cut(std::string& text, std::size_t most) {
	if(text.size() <= most) return;
	while(most > 0 && continues(text[most])) --most;
	text.resize(most);
}

/// The length of a private use character: U+E000 to U+F8FF (EE 80 80 to EF A3 BF), or planes 15 and 16 (F3 B0 to F4).
/// @param at Where it may start.
/// @return Its bytes; 0 for any other.
std::size_t privateUse(std::string_view at) noexcept {
	const auto byte = [at](std::size_t i) { return i < at.size() ? static_cast<unsigned char>(at[i]) : 0U; };
	if(byte(0) == 0xEEU || (byte(0) == 0xEFU && byte(1) < 0xA4U)) return std::min<std::size_t>(3, at.size());
	if((byte(0) == 0xF3U && byte(1) >= 0xB0U) || byte(0) == 0xF4U) return std::min<std::size_t>(4, at.size());
	return 0;
}

} // namespace

std::string spokenText(std::string_view utf8) {
	std::string text;
	text.reserve(std::min(utf8.size(), maxSpoken + 4));
	bool left = false;
	for(std::size_t i = 0; i < utf8.size() && text.size() <= maxSpoken;) {
		if(const std::size_t length = privateUse(utf8.substr(i)); length > 0) {
			left = true;
			i += length;
		} else {
			text += utf8[i++];
		}
	}
	cut(text, maxSpoken);
	if(!left) return text;
	const std::size_t first = text.find_first_not_of(' ');
	if(first == std::string::npos) return {};
	return text.substr(first, text.find_last_not_of(' ') - first + 1);
}

std::string cappedText(std::string utf8) {
	cut(utf8, maxAccessibleText);
	return utf8;
}

std::size_t codePoints(std::string_view utf8) noexcept {
	return static_cast<std::size_t>(std::ranges::count_if(utf8, [](char byte) { return !continues(byte); }));
}

} // namespace affresco::detail
