/// @file
/// @brief Composition's sameValue(): the same value whatever the order of its keys, as two values written out as JSON
/// and read back compare, without writing them out; a text that isn't UTF-8 is refused as writing it out refuses it.

#include "CompositionValues.hpp"

#include <doctest/doctest.h>

#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

using affresco::json;
using affresco::format::composing::sameValue;

namespace {

/// @brief What sameValue() told before: both values written out and read back, then compared.
/// @param a One.
/// @param b The other.
/// @return true if they are equal so.
bool writtenAndRead(const json& a, const json& b) {
	return nlohmann::json::parse(a.dump()) == nlohmann::json::parse(b.dump());
}

} // namespace

TEST_CASE("composition values: the order of keys doesn't count, at any depth") {
	CHECK(sameValue(json::parse(R"({"a": 1, "b": {"c": [1, 2], "d": null}})"),
	                json::parse(R"({"b": {"d": null, "c": [1, 2]}, "a": 1})")));
	CHECK_FALSE(sameValue(json::parse(R"({"a": 1, "b": 2})"), json::parse(R"({"a": 1, "b": 2, "c": 3})")));
	CHECK_FALSE(sameValue(json::parse(R"({"a": 1})"), json::parse(R"({"b": 1})")));
}

TEST_CASE("composition values: numbers compare as JSON reads them back: 1 and 1.0 are the same") {
	CHECK(sameValue(json(1), json(1.0)));
	CHECK(sameValue(json(1), json(1U)));
	CHECK(sameValue(json(-3), json(-3.0)));
	CHECK_FALSE(sameValue(json(1), json(1.5)));
	CHECK_FALSE(sameValue(json(1), json("1")));
	// What isn't a finite number is written out as null
	CHECK(sameValue(json(std::numeric_limits<double>::quiet_NaN()), json()));
	CHECK(sameValue(json(std::numeric_limits<double>::infinity()), json(std::numeric_limits<double>::quiet_NaN())));
	CHECK_FALSE(sameValue(json(std::numeric_limits<double>::infinity()), json(0)));
}

TEST_CASE("composition values: nested arrays compare item by item, in order") {
	CHECK(sameValue(json::parse("[[1, [2, [3]]], []]"), json::parse("[[1.0, [2, [3]]], []]")));
	CHECK_FALSE(sameValue(json::parse("[[1, [2, [3]]]]"), json::parse("[[1, [[3], 2]]]")));
	CHECK_FALSE(sameValue(json::parse("[[1]]"), json::parse("[[1], []]")));
	CHECK_FALSE(sameValue(json::array(), json::object()));
	CHECK_FALSE(sameValue(json::array(), json()));
}

TEST_CASE("composition values: a text that isn't UTF-8 is refused as writing it out refuses it, key or value") {
	const std::string broken = "a\xff";
	CHECK_THROWS_AS(static_cast<void>(sameValue(json(broken), json("a"))), json::type_error);
	CHECK_THROWS_AS(static_cast<void>(sameValue(json("a"), json(broken))), json::type_error);
	CHECK_THROWS_AS(static_cast<void>(sameValue(json{{broken, 1}}, json{{"a", 1}})), json::type_error);
	// Even where the values already differ before it
	CHECK_THROWS_AS(static_cast<void>(sameValue(json{1, broken}, json{2, "a"})), json::type_error);
	// The same error as writing it out
	std::string written, compared;
	try {
		static_cast<void>(json{{"k", broken}}.dump());
	} catch(const json::type_error& error) {
		written = error.what();
	}
	try {
		static_cast<void>(sameValue(json{{"k", broken}}, json()));
	} catch(const json::type_error& error) {
		compared = error.what();
	}
	CHECK_FALSE(written.empty());
	CHECK(compared == written);
	CHECK(sameValue(json("caf\xc3\xa9"), json("caf\xc3\xa9")));
}

TEST_CASE("composition values: every pair tells what writing out and reading back tells") {
	const std::vector<json> values = {
	    json(),
	    json(true),
	    json(false),
	    json(0),
	    json(0.0),
	    json(-0.0),
	    json(1),
	    json(1U),
	    json(1.0),
	    json(-1),
	    json(std::numeric_limits<std::uint64_t>::max()),
	    json(std::numeric_limits<std::int64_t>::min()),
	    json(1e300),
	    json(0.1),
	    json(std::numeric_limits<double>::quiet_NaN()),
	    json(""),
	    json("a"),
	    json("caf\xc3\xa9"),
	    json::array(),
	    json::object(),
	    json::parse("[1, 2]"),
	    json::parse("[2, 1]"),
	    json::parse("[1.0, 2]"),
	    json::parse(R"({"a": [1, {"b": null}]})"),
	    json::parse(R"({"a": [1.0, {"b": null}]})"),
	    json::parse(R"({"a": [1, {"b": false}]})"),
	};
	for(const json& a : values)
		for(const json& b : values) {
			CAPTURE(a.dump());
			CAPTURE(b.dump());
			CHECK(sameValue(a, b) == writtenAndRead(a, b));
		}
}
