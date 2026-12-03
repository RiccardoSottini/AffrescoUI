/// @file
/// @brief Unit tests of the Lisp notation on hostile input: bytes that aren't UTF-8 and escapes that aren't
/// characters, long runs of discards, deep nesting reached through discards and comments, and the formatter on the
/// same text; each is refused with its message, or read, without recursion as deep as the text.

#include <affresco/core/Json.hpp>
#include <affresco/notation/Notation.hpp>

#include <doctest/doctest.h>

#include <string>
#include <string_view>

using affresco::json;
using affresco::notation::Notation;
using affresco::notation::NotationError;

namespace {

/// @brief Reads a text in the Lisp notation.
/// @param text The text.
/// @return Its value.
json fromLisp(std::string_view text) { return affresco::notation::read(text, Notation::Lisp); }

/// @brief The error reading a text gives.
/// @param text The text.
/// @param formatting Whether to format the text rather than read it.
/// @return The error, or one at line 0 if it was read.
NotationError errorOf(std::string_view text, bool formatting = false) {
	try {
		if(formatting) static_cast<void>(affresco::notation::format(text));
		else static_cast<void>(fromLisp(text));
	} catch(const NotationError& error) {
		return error;
	}
	return {"", 0, 0, "it was read"};
}

/// @brief A text repeated.
/// @param text The text.
/// @param times How many times.
/// @return The text that many times.
std::string repeated(std::string_view text, std::size_t times) {
	std::string all;
	all.reserve(text.size() * times);
	for(std::size_t i = 0; i < times; ++i) all += text;
	return all;
}

} // namespace

TEST_CASE("notation_hostile_input bytes that aren't UTF-8 and escapes that aren't characters are refused") {
	const std::string notUtf8 =
	    "a string in quotes that JSON can't read: an unknown escape, a control character or bytes "
	    "that aren't UTF-8";
	for(const std::string_view text :
	    {"\"\xff\xfe\"", "\"\xed\xa0\x80\"", "\"\xf4\x90\x80\x80\"", R"("\uD800")", R"("\uDFFF")", R"("a\qb")"}) {
		INFO(text);
		const NotationError error = errorOf(text);
		CHECK(error.message() == notUtf8);
		CHECK(error.line() == 1);
		CHECK(error.column() == 1);
	}
	CHECK(errorOf(std::string("\"a\0b\"", 5)).message() == notUtf8);
	CHECK(errorOf("(a :t \"\\uD800\")").column() == 7);
	CHECK(fromLisp("\"\\uD83D\\uDE00\"") == "\xf0\x9f\x98\x80"); // a surrogate pair is one character
}

TEST_CASE("notation_hostile_input long runs of discards are read or refused without recursion") {
	CHECK(errorOf("(a " + repeated("#_ ", 100000) + "1)").message() == "expected a form to discard, found ')'");
	CHECK(fromLisp("(a :k " + repeated("#_ #_ ", 50000) + repeated("1 ", 100000) + "2)") ==
	      json::parse(R"({"type": "a", "k": 2})"));
	CHECK(errorOf("(a #_ " + repeated("(", 100000) + repeated(")", 100000) + ")").message() ==
	      "nested more than 256 levels deep");
	CHECK(errorOf("(a " + repeated("#_ [", 300) + repeated("]", 300) + " 1)").message() ==
	      "nested more than 256 levels deep");
	CHECK(errorOf("(a " + repeated("^:m ", 1000) + "1)").message().starts_with("unexpected '^:m'"));
}

TEST_CASE("notation_hostile_input the formatter refuses what the reader refuses and keeps long comments") {
	for(const std::string& text :
	    {"(a " + repeated("#_ ", 100000) + "1)", "(a " + repeated("[;c\n", 300) + repeated("]", 300) + ")",
	     "(a " + repeated("#_ [", 300) + repeated("]", 300) + " 1)"}) {
		const NotationError read = errorOf(text);
		const NotationError formatted = errorOf(text, true);
		CHECK(formatted.message() == read.message());
		CHECK(formatted.line() == read.line());
		CHECK(formatted.column() == read.column());
	}
	const std::string comments = "(a\n" + repeated(";c\n", 100000) + repeated("(b ;d\n)", 1000) + ")";
	const std::string once = affresco::notation::format(comments);
	CHECK(affresco::notation::format(once) == once);
	CHECK(fromLisp(once) == fromLisp(comments));
	CHECK(fromLisp(once)["children"].size() == 1000);
}

TEST_CASE("notation_hostile_input numbers too large for any type are refused, and long ones read as JSON does") {
	CHECK(errorOf("(a :n 1e999)").message() == "a number too large: '1e999'");
	CHECK(errorOf("(a :n ##NaN)").message() == "an id ('##NaN') outside a node");
	CHECK(fromLisp("99999999999999999999999999999") == json::parse("99999999999999999999999999999"));
	CHECK(errorOf(std::string(41, '9')).message() == "a number longer than 40 characters");
}
