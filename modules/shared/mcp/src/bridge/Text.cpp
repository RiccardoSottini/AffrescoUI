/// @file
/// Text the bridge writes for an agent or its log (Text.hpp).

#include "bridge/Text.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>

namespace affresco::mcp {

namespace {

/// Characters that aren't printable beyond ASCII, as ranges in order: controls, format characters (the ones that turn
/// text around among them), spaces other than " ", line and paragraph separators, surrogates and private ones.
constexpr std::array<std::pair<char32_t, char32_t>, 20> unprintable{{
    {0x7F, 0xA0},       {0xAD, 0xAD},       {0x600, 0x605},     {0x61C, 0x61C},     {0x6DD, 0x6DD},
    {0x70F, 0x70F},     {0x890, 0x891},     {0x8E2, 0x8E2},     {0x1680, 0x1680},   {0x180E, 0x180E},
    {0x2000, 0x200F},   {0x2028, 0x202F},   {0x205F, 0x206F},   {0x3000, 0x3000},   {0xD800, 0xF8FF},
    {0xFDD0, 0xFDEF},   {0xFEFF, 0xFEFF},   {0xFFF0, 0xFFFB},   {0xFFFE, 0xFFFF},   {0xE0000, 0x10FFFF},
}};

/// Tells whether a character shows as itself on a line.
/// @param c The character.
/// @return Whether it does.
bool shows(char32_t c) {
	if(c < 0x7F) return c >= 0x20;
	return std::ranges::none_of(unprintable, [c](const auto& range) { return c >= range.first && c <= range.second; });
}

/// Writes a character's escape: "\n", "\x1b", "\u2028" or "\U000e0001".
/// @param c The character.
/// @return It.
std::string escape(char32_t c) {
	if(c == '\n') return "\\n";
	if(c == '\r') return "\\r";
	if(c == '\t') return "\\t";
	constexpr std::string_view digits = "0123456789abcdef";
	const int length = c < 0x100 ? 2 : c < 0x10000 ? 4 : 8;
	std::string out = length == 2 ? "\\x" : length == 4 ? "\\u" : "\\U";
	for(int shift = (length - 1) * 4; shift >= 0; shift -= 4)
		out += digits[(static_cast<std::uint32_t>(c) >> static_cast<unsigned>(shift)) & 0xFU];
	return out;
}

/// Reads the character at a place in UTF-8 text.
/// @param text The text.
/// @param at Where it starts; moved past it.
/// @return It, or U+FFFD for a byte that starts none.
char32_t next(std::string_view text, std::size_t& at) {
	const auto first = static_cast<unsigned char>(text[at++]);
	if(first < 0x80) return first;
	const int more = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC2 ? 1 : 0;
	if(more == 0 || first > 0xF4) return 0xFFFD;
	char32_t c = first & (0x3FU >> static_cast<unsigned>(more));
	for(int i = 0; i < more; ++i) {
		if(at >= text.size() || (static_cast<unsigned char>(text[at]) & 0xC0U) != 0x80) return 0xFFFD;
		c = (c << 6U) | (static_cast<unsigned char>(text[at++]) & 0x3FU);
	}
	return c;
}

/// Writes a value as spacedJson() does, after what is written.
/// @param value The value; a parsed one, so its nesting is bounded.
/// @param out Where to write.
void writeSpaced(const json& value, std::string& out) {
	if(!value.is_structured()) {
		out += asciiJson(value);
		return;
	}
	out += value.is_object() ? '{' : '[';
	bool first = true;
	for(const auto& [key, item] : value.items()) {
		if(!std::exchange(first, false)) out += ", ";
		if(value.is_object()) out += asciiJson(key) + ": ";
		writeSpaced(item, out);
	}
	out += value.is_object() ? '}' : ']';
}

} // namespace

std::string printable(std::string_view text) {
	std::string out;
	out.reserve(text.size());
	for(std::size_t at = 0; at < text.size();) {
		const std::size_t start = at;
		const char32_t c = next(text, at);
		if(c == '\\') out += "\\\\";
		else if(c == 0xFFFD) out += "\xEF\xBF\xBD";
		else if(shows(c)) out += text.substr(start, at - start);
		else out += escape(c);
	}
	return out;
}

std::string plain(const json& value) {
	if(value.is_string()) return value.get<std::string>();
	if(value.is_null()) return "None";
	return value.dump(-1, ' ', false, json::error_handler_t::replace);
}

std::string printable(const json& value) { return printable(std::string_view(plain(value))); }

std::string shortened(std::string_view text) {
	std::string line = printable(text);
	if(characterCount(line) <= maxShown) return line;
	std::size_t at = 0;
	for(std::size_t count = 1; count < maxShown; ++count) static_cast<void>(next(line, at));
	return line.substr(0, at) + "…";
}

std::string asciiJson(const json& value) { return value.dump(-1, ' ', true, json::error_handler_t::replace); }

std::string spacedJson(const json& value) {
	std::string out;
	writeSpaced(value, out);
	return out;
}

std::size_t characterCount(std::string_view text) noexcept {
	return static_cast<std::size_t>(
	    std::ranges::count_if(text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80; }));
}

const json& member(const json& value, std::string_view key) {
	static const json none;
	if(!value.is_object()) return none;
	const auto found = value.find(key);
	return found == value.end() ? none : *found;
}

std::string textMember(const json& value, std::string_view key) {
	const json& found = member(value, key);
	return found.is_string() ? found.get<std::string>() : std::string();
}

bool truthy(const json& value) {
	if(value.is_boolean()) return value.get<bool>();
	if(value.is_number()) return value != 0;
	if(value.is_string()) return !value.get_ref<const std::string&>().empty();
	return !value.empty(); // null is empty
}

} // namespace affresco::mcp
