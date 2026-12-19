/// @file
/// Unit tests for the item functions groupBy and distinct (src/functions/ExpressionFunctionsItems.cpp): keys written
/// as a field's name or as an expression, equality as `==` has it, first-seen order, the empty and null cases, and
/// large lists in linear time.

#include "Expression.hpp"
#include "Helpers.hpp"

#include <doctest/doctest.h>

#include <cstddef>
#include <string>

using affresco::json;
using affresco::test::costOf;
using affresco::test::growthBelow;

namespace {

/// Evaluates a value with a state, as a screen would.
/// @param value The value: a template, `{{...}}`.
/// @param state The state it reads.
/// @return The result.
/// @throws DocumentError If the value is invalid.
json evaluate(const json& value, const json& state = json::object()) {
	static const json window = json::object(), revision = 0, event = json::object(), globals = json::object();
	static const affresco::format::Scope locals{};
	const affresco::format::Context context{state, window, revision, event, locals, globals};
	return affresco::format::evaluate(value, context, "test");
}

/// Parses JSON.
/// @param text The text.
/// @return The value.
json J(const char* text) { return json::parse(text); }

/// A collection of cards, as a lens is given one.
/// @return The cards.
json cards() {
	return J(R"({"cards": [
	    {"__identity": "a", "title": "Write", "status": "todo", "points": 2},
	    {"__identity": "b", "title": "Test", "status": "doing", "points": 2.0},
	    {"__identity": "c", "title": "Ship", "status": "todo", "points": 5},
	    {"__identity": "d", "title": "Rest", "points": null}]})");
}

} // namespace

TEST_CASE("groupBy: a field's name groups the items, in the order each key first comes") {
	const json groups = evaluate("{{groupBy(state.cards, 'status')}}", cards());
	REQUIRE(groups.size() == 3);
	CHECK(groups[0]["key"] == "todo");
	CHECK(groups[0]["items"].size() == 2);
	CHECK(groups[0]["items"][1]["title"] == "Ship"); // the items keep their order
	CHECK(groups[1]["key"] == "doing");
	CHECK(groups[2]["key"].is_null()); // a missing field groups as null
	CHECK(groups[2]["items"][0]["title"] == "Rest");
}

TEST_CASE("groupBy: an expression of `it` is the key, as sort's") {
	CHECK(evaluate("{{map(groupBy(state.cards, it.status), it.key)}}", cards()) == J(R"(["todo","doing",null])"));
	CHECK(evaluate("{{map(groupBy(state.cards, (it.points ?? 0) > 3), length(it.items))}}", cards()) == J("[3,1]"));
	CHECK(evaluate("{{map(groupBy([1, 2, 3, 4], index % 2), it.items)}}") == J("[[1,3],[2,4]]"));
	// A text that is computed is the key itself, not a field's name
	CHECK(evaluate("{{map(groupBy(state.cards, 'st' + 'atus'), it.key)}}", cards()) == J(R"(["status"])"));
}

TEST_CASE("groupBy and distinct: a call giving one text is the key itself, a text written alone a field's name") {
	// What a program's `(fn [x] "title")` is: every item's key is "title", not its title
	const json groups = evaluate("{{groupBy(state.cards, coalesce('title'))}}", cards());
	REQUIRE(groups.size() == 1u);
	CHECK(groups[0]["key"] == "title");
	CHECK(groups[0]["items"].size() == 4u);
	CHECK(evaluate("{{distinct(state.cards, coalesce('title'))}}", cards()) == J(R"(["title"])"));
	CHECK(evaluate("{{distinct(state.cards, 'title')}}", cards()) == J(R"(["Write","Test","Ship","Rest"])"));
}

TEST_CASE("groupBy: keys meet as `==` has them") {
	// 2 and 2.0 meet; null and a missing field meet
	CHECK(evaluate("{{map(groupBy(state.cards, 'points'), it.key)}}", cards()) == J("[2,5,null]"));
	// a number and its text don't; true and 1 don't
	CHECK(evaluate("{{length(groupBy([1, '1', true, 1.0], it))}}") == 3);
	// lists and objects by their contents, objects in their keys' order
	CHECK(evaluate("{{length(groupBy([[1, 2], [1, 2], [2, 1], {a: 1}, {a: 1.0}], it))}}") == 3);
	CHECK(evaluate("{{length(groupBy(['', null, [], {}], it))}}") == 4);
}

TEST_CASE("groupBy: an empty or absent list gives no groups") {
	CHECK(evaluate("{{groupBy([], 'status')}}") == json::array());
	CHECK(evaluate("{{groupBy(null, 'status')}}") == json::array());
	CHECK(evaluate("{{groupBy(state.missing, it)}}") == json::array());
	CHECK_THROWS_AS((void)evaluate("{{groupBy([1])}}"), affresco::DocumentError);
}

TEST_CASE("distinct: each value once, in the order it first comes") {
	CHECK(evaluate("{{distinct([3, 1, 3, 2, 1])}}") == J("[3,1,2]"));
	CHECK(evaluate("{{distinct(state.cards, 'status')}}", cards()) == J(R"(["todo","doing",null])"));
	CHECK(evaluate("{{distinct(state.cards, it.points)}}", cards()) == J("[2,5,null]"));
	CHECK(evaluate("{{distinct(['a', 'A', 'a', null, null, ''])}}") == J(R"(["a","A",null,""])"));
	CHECK(evaluate("{{distinct([[1], [1], {x: [1]}, {x: [1]}])}}") == J(R"([[1],{"x":[1]}])"));
	CHECK(evaluate("{{distinct([])}}") == json::array());
	CHECK(evaluate("{{distinct(null)}}") == json::array());
}

TEST_CASE("distinct: texts that look alike stay apart") {
	// Lengths in the key keep a text's own separators from joining two values into one
	CHECK(evaluate("{{length(distinct([['a', 'b'], ['a\"b'], ['ab']]))}}") == 3);
	CHECK(evaluate("{{length(distinct([{a: 'b'}, {ab: ''}]))}}") == 2);
	CHECK(evaluate("{{length(distinct([1.5, 1.50, 15]))}}") == 2);
}

TEST_CASE("groupBy and distinct: 10,000 items in linear time") {
	json many = json::array();
	for(std::size_t i = 0; i < 10000; ++i)
		many.push_back({{"id", i}, {"bucket", "b" + std::to_string(i % 97)}, {"value", static_cast<double>(i % 500)}});
	const json state = {{"many", many}};
	const json groups = evaluate("{{groupBy(state.many, 'bucket')}}", state);
	REQUIRE(groups.size() == 97);
	CHECK(groups[0]["key"] == "b0");
	CHECK(groups[0]["items"].size() == 104); // 0, 97, ..., 10,000 / 97 rounded up
	CHECK(evaluate("{{length(distinct(state.many, it.value))}}", state) == 500);
	CHECK(evaluate("{{length(distinct(state.many, 'id'))}}", state) == 10000);
	// Four times the items cost about four times as much (a quadratic search would cost sixteen)
	const auto cost = [](std::size_t size) -> double {
		json list = json::array();
		for(std::size_t i = 0; i < size; ++i) list.push_back(static_cast<int>(i));
		const json listState = {{"list", list}};
		return costOf([&] { (void)evaluate("{{distinct(state.list)}}", listState); });
	};
	CHECK(growthBelow(8.0, cost, 10000) < 8.0);
}
