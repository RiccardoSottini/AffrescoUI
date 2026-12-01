/// @file
/// @brief A compiled binding's objects and lists (Binding::evaluate(), their members appended to reserved storage)
/// against evaluate() of the same value as written: values made at random, with constants and bindings at every level
/// and objects of many keys, give the same members in the same order.

#include "Binding.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <random>
#include <string>

using affresco::json;
using namespace affresco::format;

namespace {

/// @brief A value made at random: constants, bindings reading the state and a variable, and objects and lists of
/// them, some with many members.
/// @param random The generator.
/// @param depth How many levels may still nest.
/// @return The value.
json made(std::mt19937& random, int depth) {
	const auto pick = [&random](unsigned below) {
		return std::uniform_int_distribution<unsigned>(0, below - 1U)(random);
	};
	switch(depth > 0 ? pick(6U) : pick(4U)) {
	case 0:
		return static_cast<int>(pick(9U));
	case 1:
		return "{{state.count + " + std::to_string(pick(5U)) + "}}";
	case 2:
		return "Hi {{name}} {{length(state.items)}}";
	case 3:
		return nullptr;
	case 4: {
		json object = json::object();
		for(unsigned k = 0, count = pick(2U) == 0U ? pick(40U) : pick(4U); k < count; ++k)
			object["k" + std::to_string(pick(60U))] = made(random, depth - 1); // in written order, not sorted
		return object;
	}
	default: {
		json list = json::array();
		for(unsigned k = 0, count = pick(6U); k < count; ++k) list.push_back(made(random, depth - 1));
		return list;
	}
	}
}

} // namespace

TEST_CASE("binding values: objects and lists made at random give what evaluate() gives, members in order") {
	const json state = {{"count", 3}, {"items", {1, 2, 3}}};
	const json empty = json::object();
	const Scope locals{nullptr, nullptr, {{"name", "Ada"}}, {}, {}};
	const Context context{state, empty, empty, empty, locals, empty};
	std::mt19937 random(20261130U); // NOLINT(bugprone-random-generator-seed): fixed, so a failure reproduces
	for(int round = 0; round < 500; ++round) {
		const json value = made(random, 3);
		const Binding binding(value);
		const json compiled = binding.evaluate(context, "root", "value");
		const json written = evaluate(value, context, "root.value");
		CHECK(compiled.dump() == written.dump()); // the same members, in the same order
	}
}
