/// @file
/// @brief Long chains in a document are read one link after the other, never one inside the other: what a command
/// reaches through 100,000 actions that each run the next, and a function's parameters after 100,000 quotes.

#include "CommandArguments.hpp"
#include "CommandReach.hpp"

#include <affresco/core/Json.hpp>

#include <doctest/doctest.h>

#include <string>

using affresco::json;

namespace {

/// @brief How many links the chains have: far more than a thread's stack would take, one inside the other.
constexpr int links = 100000;

} // namespace

TEST_CASE("format: what a command reaches is followed through a long chain of actions that run each other") {
	json actions = json::object();
	actions["a0"] = {{"title", "Start"}, {"do", json::array({{{"run", "a1"}}})}};
	// appended, not set by key: a document's object finds a key by reading its keys in order, so setting each one
	// would cost the test its length squared before the walk starts
	auto& members = actions.get_ref<json::object_t&>();
	for(int i = 1; i < links; ++i)
		members.emplace_back("a" + std::to_string(i), json::array({{{"run", "a" + std::to_string(i + 1)}}}));
	actions["a" + std::to_string(links)] = json::array({{{"insert", "notes"}, {"value", json::object()}}});
	const json document = {{"format", "affrescoui-screen"}, {"version", 2}, {"actions", actions}};
	const affresco::CommandReach reach = affresco::format::reachOf(document, "a0", nullptr);
	CHECK(reach.writesRecords); // the last action's write was found
	CHECK_FALSE(reach.control);
	CHECK(reach.personUses.empty());
	// and a chain that runs back into itself ends
	actions["a" + std::to_string(links)] = json::array({{{"run", "a1"}}});
	const json looped = {{"format", "affrescoui-screen"}, {"version", 2}, {"actions", actions}};
	const affresco::CommandReach loop = affresco::format::reachOf(looped, "a0", nullptr);
	CHECK_FALSE(loop.writesRecords);
	CHECK_FALSE(loop.control);
}

TEST_CASE("format: a function's parameters are read after an option whose value is behind many quotes") {
	const std::string quotes(links, '\'');
	json document = {
	    {"format", "affrescoui-screen"},
	    {"version", 2},
	    {"program", {{"main", {{"f", "(defn f :tag " + quotes + "x [card to] card)"}}}}},
	    {"actions", {{"move", {{"title", "Move"}, {"arguments", {{"card", {{"type", "string"}}}}}, {"do", "f"}}}}}};
	CHECK_NOTHROW(affresco::format::checkCommandArgumentsOf(document));
	// an argument that isn't a parameter is told, so the parameters were read past the quotes
	document["actions"]["move"]["arguments"]["from"] = {{"type", "string"}};
	CHECK_THROWS_WITH_AS(affresco::format::checkCommandArgumentsOf(document),
	                     doctest::Contains("has no parameter 'from' (it takes card, to)"), affresco::DocumentError);
}
