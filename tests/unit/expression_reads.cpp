/// @file
/// @brief The places of the state an expression reads are recorded exactly as before when a path of names and positions
/// from `state` records its place built ahead, once per evaluation (the read memo, ExpressionMachine.hpp): every row of
/// the expressions table, and expressions over a repeat's item, list functions, computed values, panels and the clock,
/// evaluated with the memo off and on, give the same values and the same read sets.

#include "Expression.hpp"
#include "ExpressionMachine.hpp"
#include "ExpressionTable.hpp"
#include "Reads.hpp"

#include <doctest/doctest.h>

#include <string>
#include <string_view>
#include <vector>

using affresco::json;

namespace {

/// @brief What evaluating a value gave: its result or its error, and what it read.
struct Recorded {
	std::string result;                ///< The value as JSON text, or the error's message.
	affresco::format::ReadSet reads{}; ///< What it read.
};

/// @brief The state and variables the expressions see: expressions.cpp's, and a repeat's item lying in the state.
struct Inputs {
	json state = json::parse(R"({"count": 3, "items": ["a", "b", "c"], "scores": [4, 9, 2], "my-list": [1, 2],
	    "name": "Ünïcødé ✓", "big": 18446744073709551615, "negative": -7, "half": 0.5, "flag": true, "none": null,
	    "empty": "", "cards": [{"title": "B", "points": 2, "done": true}, {"title": "a", "points": 5, "done": false}],
	    "object": {"z": 1, "a": 2, "m": {"k": "v"}}, "nested": {"list": [1, [2, 3], {"x": 4}]}})");     ///< state
	json window = {{"width", 800}, {"height", 600}};                                                    ///< window
	json revision = 3;                                                                                  ///< revision
	json event = {{"x", 10}, {"key", "Enter"}};                                                         ///< event
	json globals = {{"mode", "default"}, {"theme", {{"name", "light"}}}, {"proposals", json::array()}}; ///< globals
	affresco::format::Scope outer{nullptr, nullptr, {{"it", "outer"}}, {}, {}}; ///< A scope around the repeat's.
	affresco::format::Scope repeat{}; ///< A repeat's: `card` is the second card of the state, `i` its row.
	affresco::format::NodeLookup nodes = [](std::string_view id) {
		return id == "board" ? json::parse(R"({"x": 0, "y": 0, "width": 800, "height": 600})") : json();
	}; ///< `nodes.<id>`.
	affresco::format::NodeLookup computed = [](std::string_view name) {
		if(name == "total") return json(12);
		if(name == "list") return json::parse(R"([1, 2, {"a": "b"}])");
		return json();
	}; ///< `computed.<name>`.

	/// @brief Puts the repeat's item where it lies in the state.
	Inputs() {
		repeat.parent = &outer;
		repeat.vars = {{"card", state["cards"][1]}, {"i", 1}};
		repeat.fromState = "card";
		repeat.place.list = "/cards";
		repeat.place.index = "i";
		repeat.place.row = 1;
	}
};

/// @brief Evaluates a value, recording what it reads.
/// @param value The value.
/// @param inputs What it sees.
/// @param memo Whether a place read again is skipped (the read memo).
/// @return What it gave and read.
Recorded record(const json& value, const Inputs& inputs, bool memo) {
	Recorded recorded;
	affresco::format::Context context{inputs.state,  inputs.window,  inputs.revision, inputs.event,
	                                  inputs.repeat, inputs.globals, &inputs.nodes,   &inputs.computed};
	context.reads = &recorded.reads;
	affresco::format::detail::setReadMemo(memo);
	try {
		recorded.result = affresco::format::evaluate(value, context, "test").dump();
	} catch(const affresco::DocumentError& error) {
		recorded.result = std::string("error: ") + error.what();
	}
	affresco::format::detail::setReadMemo(true);
	return recorded;
}

/// @brief Expressions that read the state many ways: a repeat's item, list functions inside list functions,
/// computed values, panels, the clock, the same places again, and more places than a read set keeps.
/// @return Them.
std::vector<json> readingExpressions() {
	std::vector<json> values = {
	    "{{card.title}}",
	    "{{card.points + state.count}}",
	    "{{i + state.count}}",
	    "{{state.cards[1].title}}",
	    "{{state.cards[-1].title}}",
	    "{{state.cards[i].title + state.cards[1].title}}",
	    "{{map(state.cards, it.title + state.name)}}",
	    "{{filter(state.cards, it.points > state.count)}}",
	    "{{map(state.cards, map(state.items, it + state.empty + state.cards[0].title))}}",
	    "{{count(state.items, it == state.items[0])}}",
	    "{{reduce(state.scores, acc + it * state.count, 0)}}",
	    "{{computed.total + state.count}}",
	    "{{computed.list[2].a + state.name}}",
	    "{{nodes.board.width + state.count}}",
	    "{{now() > 0 ? state.count : 0}}",
	    "{{state.object.m.k}} {{state.object.m}}",
	    "{{state.object.m}} {{state.object.m.k}} {{state.object}}",
	    "{{state.nested.list[1][0] + state.nested.list[1][1]}}",
	    "{{state['my-list'][0] + state['my-list'][1] + state['my-list'][0]}}",
	    "{{(state.cards ?? []).length + state.count}}",
	    "{{state}}",
	    "{{state.count.length}}",
	    "{{map(state.cards, card.title + it.title + state.count)}}",
	    "{{map(state.items, index + state.count)}}",
	    "{{state.items[state.count - 2]}}",
	    "{{sort(state.cards, it.points)[0].title + state.name}}",
	    "{{find(state.cards, it.done == state.flag).title}}",
	    "{{state.items[0]}}{{state.items[0]}}{{state.items}}{{state.items[1]}}",
	    "{{it + state.count}}",
	    "{{missing.thing + state.count}}",
	    json::parse(R"({"$path": "state.items[1]"})"),
	    json::parse(R"({"$object": {"a": "{{state.count}}", "b": "{{state.count}}", "c": "{{card.done}}"}})"),
	    json::parse(R"(["{{state.half}}", "{{state.half}}", "{{state.negative}}"])"),
	};
	std::string distinct, again; // more places than a read set keeps (Reads.hpp, maxReadPaths), and each read twice
	for(int i = 0; i < 40; ++i) distinct += (i ? " ?? state.place" : "state.place") + std::to_string(i);
	for(int round = 0; round < 3; ++round)
		for(int i = 0; i < 12; ++i) again += (again.empty() ? "state.key" : ", state.key") + std::to_string(i);
	values.emplace_back("{{" + distinct + "}}");
	values.emplace_back("{{[" + again + "]}}");
	values.emplace_back("{{map(range(3), " + distinct + ")}}");
	return values;
}

/// @brief Checks that the memo off and on give the same value and read set.
/// @param value The value.
/// @param inputs What it sees.
void checkSame(const json& value, const Inputs& inputs) {
	CAPTURE(value.dump().substr(0, 100));
	const Recorded off = record(value, inputs, false), on = record(value, inputs, true);
	CHECK(on.result == off.result);
	CHECK(on.reads.paths == off.reads.paths);
	CHECK(on.reads.always == off.reads.always);
	CHECK(on.reads.why == off.reads.why);
}

} // namespace

TEST_CASE("expression reads: every row of the expressions table records the same reads with the memo on and off") {
	const Inputs inputs;
	const std::vector<json> table = expressionTableValues();
	CHECK(table.size() >= 280);
	for(const json& value : table) checkSame(value, inputs);
}

TEST_CASE("expression reads: paths of the state, a repeat's item, lists, computed, panels and the clock") {
	const Inputs inputs;
	const std::vector<json> values = readingExpressions();
	CHECK(values.size() >= 30);
	for(const json& value : values) checkSame(value, inputs);
}

TEST_CASE("expression reads: what is recorded, by kind of read") {
	const Inputs inputs;
	const Recorded item = record("{{card.points + state.count}}", inputs, true);
	CHECK(item.reads.paths == std::vector<std::string>{"/cards/1/points", "/count"});
	const Recorded repeated = record("{{map(state.items, it + state.count)}}", inputs, true);
	CHECK(repeated.reads.paths == std::vector<std::string>{"/items", "/count"});
	const Recorded negative = record("{{state.cards[-1].title}}", inputs, true);
	CHECK(negative.reads.paths == std::vector<std::string>{"/cards/-1/title"});
	const Recorded panel = record("{{nodes.board.width}}", inputs, true);
	CHECK(panel.reads.why == affresco::format::AlwaysReason::Geometry);
	const Recorded clock = record("{{now()}}", inputs, true);
	CHECK(clock.reads.why == affresco::format::AlwaysReason::Clock);
	const Recorded many = record(readingExpressions()[readingExpressions().size() - 3], inputs, true);
	CHECK(many.reads.paths.size() <= affresco::format::maxReadPaths);
}
