/// @file
/// Reads the tokens of a GraphQL document (Lexer.hpp).

#include "Lexer.hpp"

#include <algorithm>
#include <limits>
#include <vector>

namespace affresco::graphql {

namespace {

/// Whether a byte is a digit. @param c It. @return true if so.
bool isDigit(char c) noexcept { return c >= '0' && c <= '9'; }

/// Whether a byte starts a name. @param c It. @return true if so.
bool startsName(char c) noexcept { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }

/// Whether a byte is a space of a line. @param c It. @return true if so.
bool isBlank(char c) noexcept { return c == ' ' || c == '\t'; }

/// Whether a code point is half of a pair (UTF-16). @param code It. @param first The first half's lowest.
/// @return true if so.
bool isHalf(std::uint32_t code, std::uint32_t first) noexcept { return code >= first && code < first + 0x400; }

/// Writes a code point as UTF-8. @param out Gets it. @param code It.
void writeCode(std::string& out, std::uint32_t code) {
	const auto byte = [&](std::uint32_t bits) { out += static_cast<char>(bits); };
	if(code < 0x80) return byte(code);
	if(code < 0x800) byte(0xC0U | (code >> 6U));
	else if(code < 0x10000) {
		byte(0xE0U | (code >> 12U));
		byte(0x80U | ((code >> 6U) & 0x3FU));
	} else {
		byte(0xF0U | (code >> 18U));
		byte(0x80U | ((code >> 12U) & 0x3FU));
		byte(0x80U | ((code >> 6U) & 0x3FU));
	}
	byte(0x80U | (code & 0x3FU));
}

/// Splits a text into its lines. @param text The text. @return They.
std::vector<std::string> linesOf(const std::string& text) {
	std::vector<std::string> lines(1);
	for(std::size_t i = 0; i < text.size(); ++i) {
		if(text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') continue;
		if(text[i] == '\n' || text[i] == '\r') lines.emplace_back();
		else lines.back() += text[i];
	}
	return lines;
}

/// A block text without the indentation its lines share, and without the empty lines around it.
/// @param raw The text. @return It.
std::string dedented(const std::string& raw) {
	std::vector<std::string> lines = linesOf(raw);
	const auto margin = [](const std::string& line) {
		return static_cast<std::size_t>(std::ranges::find_if_not(line, isBlank) - line.begin());
	};
	std::size_t shared = std::numeric_limits<std::size_t>::max();
	for(std::size_t i = 1; i < lines.size(); ++i)
		if(const std::size_t own = margin(lines[i]); own < lines[i].size()) shared = std::min(shared, own);
	for(std::size_t i = 1; i < lines.size(); ++i) lines[i].erase(0, std::min(shared, lines[i].size()));
	const auto empty = [&](const std::string& line) { return margin(line) == line.size(); };
	while(!lines.empty() && empty(lines.back())) lines.pop_back();
	std::string out;
	bool begun = false;
	for(const std::string& line : lines) {
		if(!begun && empty(line)) continue;
		if(begun) out += '\n';
		out += line;
		begun = true;
	}
	return out;
}

} // namespace

Lexer::Lexer(std::string_view text) : text_(text) {
	if(text.size() > Limits::bytes)
		throw SyntaxError("This document is longer than " + std::to_string(Limits::bytes) + " bytes.", {1, 1}, true);
	if(text.starts_with("\xEF\xBB\xBF")) place_ = lineStart_ = 3; // a byte order mark
}

char Lexer::peek(std::size_t ahead) const noexcept {
	return place_ + ahead < text_.size() ? text_[place_ + ahead] : '\0';
}

char Lexer::take() noexcept {
	const char c = text_[place_++];
	if(c == '\n' || (c == '\r' && peek() != '\n')) {
		++line_;
		lineStart_ = place_;
	}
	return c;
}

void Lexer::skip() {
	while(!over()) {
		const char c = peek();
		if(c == '#')
			while(!over() && peek() != '\n' && peek() != '\r') ++place_;
		else if(isBlank(c) || c == '\n' || c == '\r' || c == ',') take();
		else return;
	}
}

Token Lexer::next() {
	skip();
	Token token{.kind = Token::Kind::End, .text = "", .at = here()};
	if(over()) return token;
	if(++count_ > Limits::tokens)
		throw SyntaxError("This document has more than " + std::to_string(Limits::tokens) + " words and marks.",
		                  token.at, true);
	const char c = peek();
	if(startsName(c)) {
		token.kind = Token::Kind::Name;
		token.text = name();
	} else if(isDigit(c) || c == '-') {
		number(token);
	} else if(c == '"') {
		token.kind = Token::Kind::String;
		token.text = text_.substr(place_).starts_with(R"(""")") ? block(token.at) : text(token.at);
	} else if(text_.substr(place_).starts_with("...")) {
		token.kind = Token::Kind::Mark;
		token.text = "...";
		place_ += 3;
	} else if(std::string_view("!$&():=@[]{|}").contains(c)) {
		token.kind = Token::Kind::Mark;
		token.text = std::string(1, take());
	} else {
		throw SyntaxError("This isn't GraphQL.", token.at);
	}
	return token;
}

std::string Lexer::name() {
	const std::size_t start = place_;
	while(startsName(peek()) || isDigit(peek())) ++place_;
	return std::string(text_.substr(start, place_ - start));
}

std::string Lexer::digits(Location at) {
	const std::size_t start = place_;
	while(isDigit(peek())) ++place_;
	if(start == place_) throw SyntaxError("This isn't a number.", at);
	return std::string(text_.substr(start, place_ - start));
}

void Lexer::number(Token& token) {
	token.kind = Token::Kind::Int;
	if(peek() == '-') token.text += take();
	const std::string whole = digits(token.at);
	if(whole.size() > 1 && whole.front() == '0') throw SyntaxError("A number doesn't start with 0.", token.at);
	token.text += whole;
	if(peek() == '.') {
		token.kind = Token::Kind::Float;
		token.text += take();
		token.text += digits(token.at);
	}
	if(peek() == 'e' || peek() == 'E') {
		token.kind = Token::Kind::Float;
		token.text += take();
		if(peek() == '+' || peek() == '-') token.text += take();
		token.text += digits(token.at);
	}
	if(startsName(peek()) || peek() == '.') throw SyntaxError("A number ends before a name.", token.at);
	if(token.text.size() > Limits::numberLength) throw SyntaxError("This number is too long.", token.at, true);
}

std::string Lexer::text(Location at) {
	take(); // the quote
	std::string out;
	while(true) {
		if(over() || peek() == '\n' || peek() == '\r') throw SyntaxError("This text doesn't end.", at);
		const char c = take();
		if(c == '"') return out;
		if(c == '\\') escape(out);
		else out += c;
	}
}

void Lexer::escape(std::string& out) {
	const Location at = here();
	static constexpr std::string_view written = "\"\\/bfnrt";
	static constexpr std::string_view meant = "\"\\/\b\f\n\r\t";
	const char c = over() ? '\0' : take();
	if(const std::size_t which = written.find(c); which != std::string_view::npos) {
		out += meant[which];
		return;
	}
	if(c != 'u') throw SyntaxError("There is no such escape in a text.", at);
	std::uint32_t code = hexadecimal();
	if(isHalf(code, 0xD800)) {
		if(peek() != '\\' || peek(1) != 'u') throw SyntaxError("This is half of a character.", at);
		place_ += 2;
		const std::uint32_t second = hexadecimal();
		if(!isHalf(second, 0xDC00)) throw SyntaxError("This is half of a character.", at);
		code = 0x10000 + ((code - 0xD800) << 10U) + (second - 0xDC00);
	} else if(isHalf(code, 0xDC00) || code > 0x10FFFF) {
		throw SyntaxError("There is no such character.", at);
	}
	writeCode(out, code);
}

std::uint32_t Lexer::hexadecimal() {
	const Location at = here();
	const bool braces = peek() == '{';
	if(braces) ++place_;
	std::uint32_t code = 0;
	std::size_t count = 0;
	for(; count < (braces ? 8U : 4U); ++count) {
		const char c = peek();
		const std::size_t digit = std::string_view("0123456789abcdef0123456789ABCDEF").find(c);
		if(c == '\0' || digit == std::string_view::npos) break;
		code = (code << 4U) | static_cast<std::uint32_t>(digit % 16);
		++place_;
	}
	if(count == 0 || (!braces && count != 4) || (braces && peek() != '}'))
		throw SyntaxError("A character's number is written \\u00e8 or \\u{e8}.", at);
	if(!braces) return code;
	++place_;
	if(isHalf(code, 0xD800) || isHalf(code, 0xDC00)) throw SyntaxError("There is no such character.", at);
	return code;
}

std::string Lexer::block(Location at) {
	place_ += 3;
	std::string raw;
	while(true) {
		if(over()) throw SyntaxError("This text doesn't end.", at);
		const std::string_view rest = text_.substr(place_);
		if(rest.starts_with(R"(""")")) {
			place_ += 3;
			return dedented(raw);
		}
		if(rest.starts_with(R"(\""")")) {
			raw += R"(""")";
			place_ += 4;
			continue;
		}
		raw += take();
	}
}

} // namespace affresco::graphql
