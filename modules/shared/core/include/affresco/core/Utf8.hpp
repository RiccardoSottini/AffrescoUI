#pragma once

/// @file
/// UTF-8 and UTF-32 conversion, and cutting a text between characters.

#include <cstddef>
#include <string>
#include <string_view>

namespace affresco::detail {

/// Appends a code point as UTF-8.
/// @param out The string.
/// @param cp The code point; invalid ones become U+FFFD.
inline void appendUtf8(std::string& out, char32_t cp) {
	const auto byte = [&](char32_t value) { out.push_back(static_cast<char>(value)); };

	if(cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) cp = 0xFFFD; // not encodable: replacement character

	if(cp < 0x80) {
		byte(cp);
	} else if(cp < 0x800) {
		byte(0xC0 | (cp >> 6));
		byte(0x80 | (cp & 0x3F));
	} else if(cp < 0x10000) {
		byte(0xE0 | (cp >> 12));
		byte(0x80 | ((cp >> 6) & 0x3F));
		byte(0x80 | (cp & 0x3F));
	} else {
		byte(0xF0 | (cp >> 18));
		byte(0x80 | ((cp >> 12) & 0x3F));
		byte(0x80 | ((cp >> 6) & 0x3F));
		byte(0x80 | (cp & 0x3F));
	}
}

/// Encodes code points as UTF-8.
/// @param text The code points.
/// @return UTF-8 text.
inline std::string toUtf8(std::u32string_view text) {
	std::string out;
	out.reserve(text.size());
	for(const char32_t cp : text) appendUtf8(out, cp);
	return out;
}

/// One decoded character and the bytes it took.
struct Decoded {
	char32_t codepoint; ///< The character, or U+FFFD for an invalid sequence.
	std::size_t length; ///< Bytes read: at least one.
};

/// What a multi-byte sequence's lead byte says about it.
struct Lead {
	std::size_t length = 0;    ///< Bytes in the sequence; 0 if no valid sequence starts with this byte.
	char32_t bits = 0;         ///< The code point bits the lead byte carries.
	unsigned char low = 0x80;  ///< The lowest valid second byte.
	unsigned char high = 0xBF; ///< The highest valid second byte (later bytes are always 0x80..0xBF).
};

/// Reads a lead byte of 0x80 or more, following the Unicode standard's well-formed sequences (table 3-7).
/// @param lead The byte.
/// @return Its sequence; length 0 for a continuation byte or a byte no valid sequence starts with.
constexpr Lead readLead(unsigned char lead) noexcept {
	if(lead >= 0xC2 && lead <= 0xDF) return {.length = 2, .bits = lead & 0x1Fu};
	if(lead >= 0xE0 && lead <= 0xEF) {
		Lead three{.length = 3, .bits = lead & 0x0Fu};
		if(lead == 0xE0) three.low = 0xA0;  // overlong below U+0800
		if(lead == 0xED) three.high = 0x9F; // surrogates U+D800..U+DFFF
		return three;
	}
	if(lead >= 0xF0 && lead <= 0xF4) {
		Lead four{.length = 4, .bits = lead & 0x07u};
		if(lead == 0xF0) four.low = 0x90;  // overlong below U+10000
		if(lead == 0xF4) four.high = 0x8F; // above U+10FFFF
		return four;
	}
	return {};
}

/// Decodes the character at the start of UTF-8 text, following the Unicode standard's well-formed sequences
/// (table 3-7): no overlong forms, no surrogates, nothing above U+10FFFF.
/// @param text UTF-8 text, not empty.
/// @return The character. An invalid sequence becomes one U+FFFD for its longest valid start (at least one byte), as
/// Unicode recommends, so the bytes after it are decoded as they are.
inline Decoded decodeUtf8(std::string_view text) noexcept {
	const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
	const unsigned char first = byte(0);
	if(first < 0x80) return {first, 1};

	const Lead lead = readLead(first);
	if(lead.length == 0) return {0xFFFD, 1}; // a continuation byte, or a lead byte no valid sequence has
	const std::size_t length = lead.length;
	const unsigned char low = lead.low, high = lead.high;
	char32_t cp = lead.bits;

	for(std::size_t k = 1; k < length; ++k) {
		const unsigned char next = k < text.size() ? byte(k) : 0;
		const bool valid = k == 1 ? next >= low && next <= high : next >= 0x80 && next <= 0xBF;
		if(!valid) return {0xFFFD, k};
		cp = (cp << 6) | (next & 0x3Fu);
	}
	return {cp, length};
}

/// Decodes UTF-8.
/// @param text UTF-8 text.
/// @return The code points; each invalid or truncated sequence becomes one U+FFFD (see decodeUtf8()).
inline std::u32string fromUtf8(std::string_view text) {
	std::u32string out;
	out.reserve(text.size());

	while(!text.empty()) {
		const Decoded decoded = decodeUtf8(text);
		out.push_back(decoded.codepoint);
		text.remove_prefix(decoded.length);
	}

	return out;
}

/// Decodes UTF-8 into a string, reusing its storage (see fromUtf8()).
/// @param out Gets the code points.
/// @param text UTF-8 text.
inline void decodeInto(std::u32string& out, std::string_view text) {
	out.clear();
	while(!text.empty()) {
		const Decoded decoded = decodeUtf8(text);
		out.push_back(decoded.codepoint);
		text.remove_prefix(decoded.length);
	}
}

} // namespace affresco::detail

namespace affresco {

/// A text cut to a size, at a character boundary (UTF-8).
/// @param text The text.
/// @param most The most bytes.
/// @return The text, at most @p most bytes.
[[nodiscard]] inline std::string cutToCharacter(std::string text, std::size_t most) {
	if(text.size() <= most) return text;
	std::size_t end = most;
	while(end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) --end; // not inside a character
	text.resize(end);
	return text;
}

} // namespace affresco
