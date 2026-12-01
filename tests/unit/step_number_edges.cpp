/// @file
/// @brief Steps given numbers at the edges of what JSON holds: an increment of an integer above the largest signed one,
/// and an editor's line and column far past the text or below its start, are read as numbers, never wrapped or cast
/// out of range.

#include "CommandRunApp.hpp"

#include <affresco/render/TextEditor.hpp>

#include <doctest/doctest.h>

#include <cstdint>
#include <limits>
#include <string>

using commandrun::App;
using commandrun::command;
using commandrun::json;
using commandrun::screen;

namespace {

constexpr std::uint64_t largest = std::numeric_limits<std::uint64_t>::max(); ///< An integer no signed one holds.

/// @brief Runs an increment of "big" by an amount from a state, and gives what "big" holds then.
/// @param big What it holds before.
/// @param by The amount.
/// @return What it holds after.
json incremented(const json& big, const json& by) {
	App app(
	    screen({{"n", 0}, {"big", big}}, {{"go", command(json::array({{{"increment", "state.big"}, {"by", by}}}))}}));
	REQUIRE_FALSE(app.run("go").failed);
	CHECK(app.errors.empty());
	return app.repository.state()["big"];
}

/// @brief Types "!" in an editor holding "ab\ncd", at a line and a column.
/// @param line The line.
/// @param column The column.
/// @return The editor's text after.
std::string typedAt(const json& line, const json& column) {
	const json editor = {{"type", "column"},
	                     {"id", "root"},
	                     {"children", json::array({{{"id", "code"}, {"type", "editor"}, {"text", "ab\ncd"}}})}};
	const json steps =
	    json::array({{{"edit", "type"}, {"text", "!"}, {"in", "#code"}, {"line", line}, {"column", column}}});
	App app(screen({{"n", 0}}, {{"go", steps}}, {{"root", editor}}));
	app.act("go");
	return dynamic_cast<affresco::TextEditor&>(*app.window->root().findById("code")).text();
}

} // namespace

TEST_CASE("format: increment adds to an integer above the largest signed one as a number, not a negative one") {
	const json sum = incremented(largest, 1);
	CHECK(sum.is_number_float());
	CHECK(sum.get<double>() == static_cast<double>(largest) + 1.0);
	const json bySum = incremented(1, largest);
	CHECK(bySum.is_number_float());
	CHECK(bySum.get<double>() == static_cast<double>(largest) + 1.0);
	// integers that fit stay integers, as before
	const json fits = incremented(std::numeric_limits<std::int64_t>::max() - 1, 1);
	CHECK(fits.is_number_integer());
	CHECK(fits.get<std::int64_t>() == std::numeric_limits<std::int64_t>::max());
	CHECK(incremented(5, -7) == -2);
}

TEST_CASE("format: an editor's line and column far past the text, or below its start, are its ends") {
	CHECK(typedAt(2, 2) == "ab\nc!d"); // as before
	CHECK(typedAt(2.7, 1.2) == "ab\n!cd");
	CHECK(typedAt(1e300, 1e300) == "ab\ncd!");
	CHECK(typedAt(2, 1e300) == "ab\ncd!");
	CHECK(typedAt(largest, largest) == "ab\ncd!");
	CHECK(typedAt(-1e300, -1e300) == "!ab\ncd");
	CHECK(typedAt(0, 0) == "!ab\ncd");
}
