#pragma once

/// @file
/// The tokens of a GraphQL document, one at a time and counted.

#include "affresco/graphql/Document.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace affresco::graphql {

/// A token.
struct Token {
	/// What it is.
	enum class Kind : std::uint8_t {
		End,    ///< The document's end.
		Mark,   ///< `{`, `...`: its text says which.
		Name,   ///< `menu`
		Int,    ///< `3`
		Float,  ///< `3.5`
		String, ///< `"three"`, `"""three"""`
	};
	Kind kind = Kind::End; ///< What it is.
	std::string text;      ///< As written; a text is decoded.
	Location at;           ///< Where it starts.
};

/// Reads tokens.
class Lexer {
public:
	/// Starts at a document's first. @param text The document, which outlives this.
	/// @throws SyntaxError If it is too long.
	explicit Lexer(std::string_view text);
	/// The next token. @return It; again and again the end, once it is there.
	/// @throws SyntaxError If what follows isn't one, or there were too many.
	[[nodiscard]] Token next();

private:
	/// Whether nothing is left. @return true if so.
	[[nodiscard]] bool over() const noexcept { return place_ >= text_.size(); }
	/// The byte some places on. @param ahead How many. @return It, or 0 past the end.
	[[nodiscard]] char peek(std::size_t ahead = 0) const noexcept;
	/// Where the next byte is. @return The place.
	[[nodiscard]] Location here() const noexcept { return {line_, place_ - lineStart_ + 1}; }
	/// Goes past a byte, and counts lines. @return It.
	char take() noexcept;
	/// Goes past spaces, commas and comments.
	void skip();
	/// Reads a name. @return It.
	[[nodiscard]] std::string name();
	/// Reads digits. @param at Where the number starts. @return They, at least one.
	[[nodiscard]] std::string digits(Location at);
	/// Reads a number. @param token Gets it.
	void number(Token& token);
	/// Reads a text in quotes. @param at Where it starts. @return It, decoded.
	[[nodiscard]] std::string text(Location at);
	/// Reads what follows a backslash. @param out Gets the character.
	void escape(std::string& out);
	/// Reads the digits of `\u`. @return The code point, or half of one.
	[[nodiscard]] std::uint32_t hexadecimal();
	/// Reads a block text, its indentation taken off. @param at Where it starts. @return It.
	[[nodiscard]] std::string block(Location at);

	std::string_view text_;     ///< The document.
	std::size_t place_ = 0;     ///< The next byte.
	std::size_t line_ = 1;      ///< Its line.
	std::size_t lineStart_ = 0; ///< Where its line starts.
	std::size_t count_ = 0;     ///< Tokens so far.
};

} // namespace affresco::graphql
