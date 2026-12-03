/// @file
/// @brief format::readUpTo reads a stream whole up to its limit, and stops past it: a file read after its size was
/// checked is never read further than the limit, whatever it grew to.

#include "BoundedRead.hpp"

#include <doctest/doctest.h>

#include <cstddef>
#include <optional>
#include <sstream>
#include <string>

namespace {

/// @brief Reads a text through readUpTo().
/// @param text The text.
/// @param limit The limit.
/// @return What it gave.
std::optional<std::string> readText(const std::string& text, std::size_t limit) {
	std::istringstream in(text);
	return affresco::format::readUpTo(in, limit);
}

} // namespace

TEST_CASE("format: a bounded read gives the whole stream up to its limit, and nothing past it") {
	CHECK(readText("", 0) == std::string());
	CHECK(readText("abc", 3) == "abc");
	CHECK(readText("abc", 100) == "abc");
	CHECK_FALSE(readText("abc", 2).has_value());
	CHECK_FALSE(readText("a", 0).has_value());
	// longer than one chunk read
	const std::string big((std::size_t{200} * 1024U) + 7U, 'x');
	CHECK(readText(big, big.size()) == big);
	CHECK_FALSE(readText(big, big.size() - 1).has_value());
	CHECK_FALSE(readText(big, std::size_t{64} * 1024U).has_value());
}
