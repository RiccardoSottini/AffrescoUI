/// @file
/// @brief What a command run changed, worked out only under the places its steps marked (patchUnder()), is exactly
/// the patch of the whole state (json::diff()), operation for operation and in its order: for each kind of state step,
/// a list replaced, a key removed, nested lists, a record write beside a state write and a refused run, with verify
/// mode comparing the two on every run; and patchUnder() alone, over values where its places can or can't tell.

#include "CommandRunApp.hpp"
#include "Helpers.hpp"
#include "RunPatch.hpp"

#include <doctest/doctest.h>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

using affresco::format::patchUnder;
using commandrun::App;
using commandrun::command;
using commandrun::json;
using commandrun::screen;

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// throws, failing the test

namespace {

/// @brief The state the runs start from: keys out of alphabetical order, a list, nested lists and records in a list.
/// @return It.
json startState() {
	return json::parse(R"({
		"n": 1, "flag": false, "list": [1, 2, 3], "other": 0,
		"obj": { "z": 1, "a": 2, "m": 3 },
		"grid": [[1, 2], [3, 4]],
		"cards": [ { "id": "c1", "title": "Write" }, { "id": "c2", "title": "Ship" } ],
		"added": null
	})");
}

/// @brief A JSON Patch of the state, its paths under "/state", as a run reports it.
/// @param patch The patch.
/// @return It.
json underState(json patch) {
	for(json& operation : patch) operation["path"] = "/state" + operation["path"].get<std::string>();
	return patch;
}

/// @brief An app with verify mode on: each run's patch is also compared with the whole state's.
struct CheckedApp {
	bool verify = start(); ///< Verify mode, on as the runtime started.
	App app;               ///< The app.

	/// @brief Builds it.
	/// @param document The document.
	explicit CheckedApp(const json& document) : app(document) { affresco::test::verifyNextRuntimes(false); }

	/// @brief Turns verify mode on for the runtime made next.
	/// @return true.
	static bool start() {
		affresco::test::verifyNextRuntimes(true);
		return true;
	}
};

/// @brief Runs a command of steps and checks what it reports against the whole state's patch.
/// @param steps The command's steps.
/// @param operations How many operations the patch has.
void checkRun(const json& steps, std::size_t operations) {
	CAPTURE(steps);
	CheckedApp checked(screen(startState(), {{"go", command(steps)}}, {{"models", commandrun::notesModel()}}));
	App& app = checked.app;
	const json before = app.repository.state();
	const std::size_t under = affresco::format::testing::patchesUnder();
	const affresco::CommandOutcome outcome = app.run("go");
	REQUIRE_FALSE(outcome.failed);
	const json after = app.repository.state();
	const json whole = json::diff(before, after);
	CAPTURE(whole);
	CHECK(outcome.changed == underState(whole));
	CHECK(whole.size() == operations);
	CHECK(affresco::format::testing::patchesUnder() == under + 1); // the short way was taken
	CHECK(app.errors.empty());
}

/// @brief Checks patchUnder() gives json::diff()'s patch.
/// @param before The value before.
/// @param after The value after.
/// @param places The places changed.
void checkSame(const json& before, const json& after, const std::vector<std::string>& places) {
	CAPTURE(before);
	CAPTURE(after);
	const std::optional<json> patch = patchUnder(before, after, places);
	REQUIRE(patch.has_value());
	CHECK(*patch == json::diff(before, after));
}

} // namespace

TEST_CASE("format: a run's patch worked out under its places is the whole state's, for each state step") {
	checkRun(json::array({{{"set", "state.n"}, {"to", 2}}}), 1);
	checkRun(json::array({{{"toggle", "state.flag"}}}), 1);
	checkRun(json::array({{{"increment", "state.n"}, {"by", 3}}}), 1);
	checkRun(json::array({{{"push", "state.list"}, {"value", 4}}}), 1);
	checkRun(json::array({{{"remove", "state.list"}, {"at", 0}}}), 3);
	checkRun(json::array({{{"insert", "notes"}, {"value", {{"title", "a"}}}, {"into", "state.added"}}}), 1);
	checkRun(json::array({{{"set", "state.cards[1].title"}, {"to", "Shipped"}}}), 1);
}

TEST_CASE("format: a run's patch worked out under its places is the whole state's, for whole values and keys") {
	checkRun(json::array({{{"set", "state.list"}, {"to", json::array({9})}}}), 3); // a list replaced
	checkRun(json::array({{{"remove", "state.other"}}}), 1);                       // a key removed
	checkRun(json::array({{{"set", "state.fresh"}, {"to", {{"k", 1}}}}}), 1);      // a key added
	checkRun(json::array({{{"set", "state.n"}, {"to", "text"}}}), 1);              // a value of another type
	// keys changed in an order other than the object's: the patch follows the object's
	checkRun(json::array({{{"set", "state.obj.a"}, {"to", 20}}, {{"set", "state.obj.z"}, {"to", 10}}}), 2);
	checkRun(
	    json::array(
	        {{{"set", "state.obj.y"}, {"to", 1}}, {{"set", "state.obj.b"}, {"to", 2}}, {{"remove", "state.obj.m"}}}),
	    3);
	// several keys of the state, in another order than the state's
	checkRun(json::array(
	             {{{"push", "state.list"}, {"value", 4}}, {{"set", "state.n"}, {"to", 5}}, {{"toggle", "state.flag"}}}),
	         3);
	// a set that writes what was there already: no operation
	checkRun(json::array({{{"set", "state.n"}, {"to", 2}}, {{"set", "state.n"}, {"to", 1}}}), 0);
}

TEST_CASE("format: a run's patch worked out under its places is the whole state's, in nested lists") {
	checkRun(json::array({{{"push", "state.grid[0]"}, {"value", 5}}}), 1);
	checkRun(json::array({{{"remove", "state.grid[1]"}, {"at", 0}}}), 2);
	checkRun(json::array({{{"set", "state.grid[1][1]"}, {"to", 40}}, {{"set", "state.grid[0][0]"}, {"to", 10}}}), 2);
	checkRun(
	    json::array({{{"push", "state.grid"}, {"value", json::array({5})}}, {{"push", "state.grid[0]"}, {"value", 6}}}),
	    2);
	// as many keys as a run reports in full, each a place of its own
	checkRun(json::array({{{"forEach", "{{range(60)}}"},
	                       {"as", "i"},
	                       {"do", json::array({{{"set", "state.obj.k{{i}}"}, {"to", "{{i}}"}}})}}}),
	         60);
}

TEST_CASE("format: a run's patch worked out under its places is the whole state's beside a record write") {
	checkRun(json::array({{{"insert", "notes"}, {"value", {{"title", "a"}}}}, {{"set", "state.n"}, {"to", 7}}}), 1);
}

TEST_CASE("format: a refused run is rolled back whole, whichever way its patch would be worked out") {
	CheckedApp checked(screen(
	    startState(),
	    {{"go", command(json::array({{{"set", "state.n"}, {"to", 5}}, {{"push", "state.list"}, {"value", 4}}}))}}));
	App& app = checked.app;
	app.control.denial = [](std::string_view, const json&, const json& after) -> std::optional<std::string> {
		if(after["n"] == 5) return "data rule: 'agent/x' may not write /state/n";
		return std::nullopt;
	};
	const json before = app.repository.state();
	const affresco::CommandOutcome outcome = app.run("go");
	CHECK(outcome.failed);
	CHECK(outcome.changed.empty());
	CHECK(app.repository.state() == before);
	// the next run, after the roll back, is reported exactly
	app.control.denial = nullptr;
	const affresco::CommandOutcome next = app.run("go");
	REQUIRE_FALSE(next.failed);
	CHECK(next.changed == underState(json::diff(before, app.repository.state())));
	CHECK(next.changed.size() == 2);
}

TEST_CASE("format: patchUnder gives json::diff's patch where its places tell") {
	const json before = startState();
	json after = before;
	after["obj"]["a"] = 5;
	after["obj"]["z"] = json::array({1});
	after["obj"]["q"] = 1;
	after["obj"]["b"] = 2;
	after["obj"].erase("m");
	checkSame(before, after, {"/obj/a", "/obj/q", "/obj/m", "/obj/z", "/obj/b"});
	checkSame(before, after, {"/obj"});
	checkSame(before, after, {"/obj/m", "/obj/b", "/obj/z", "/obj/a", "/obj/q", "/n", "/~g/proposals", "/~v/runs"});
	// a list that grew, marked itself; and items of lists of the same length
	after = before;
	after["list"].push_back(4);
	after["grid"][1][0] = 30;
	after["cards"][0]["title"] = "Rewrite";
	checkSame(before, after, {"/grid/1/0", "/list", "/cards/0/title"});
	checkSame(before, after, {"/grid/1", "/list", "/cards/0"});
	// keys that need escaping
	json escaped = {{"a/b", 1}, {"c~d", 2}, {"", 3}};
	json changed = escaped;
	changed["a/b"] = 10;
	changed["c~d"] = 20;
	changed[""] = 30;
	checkSame(escaped, changed, {"/a~1b", "/c~0d", "/"});
	// nothing changed: no operation, places or none
	checkSame(before, before, {"/n", "/obj/a"});
	checkSame(before, before, {});
	// a place under a value without keys, which kept it: nothing there
	checkSame(before, before, {"/n/deeper"});
}

TEST_CASE("format: patchUnder can't tell, and says so, when something changed outside its places") {
	const json before = startState();
	json after = before;
	after["list"].push_back(4);
	CHECK_FALSE(patchUnder(before, after, std::vector<std::string>{"/list/0"}).has_value()); // the list grew
	after = before;
	after["obj"] = 3;
	CHECK_FALSE(patchUnder(before, after, std::vector<std::string>{"/obj/a"}).has_value()); // a type changed above
	after = before;
	after["n"] = 2;
	CHECK_FALSE(patchUnder(before, after, std::vector<std::string>{"/n/deeper"}).has_value()); // the value above
	CHECK_FALSE(patchUnder(before, after, std::vector<std::string>{""}).has_value());          // the whole state
	CHECK_FALSE(patchUnder(before, after, std::vector<std::string>{"n"}).has_value());         // not a pointer
	CHECK_FALSE(patchUnder(before, after, std::vector<std::string>{"/a~2b"}).has_value());     // a bad escape
	CHECK_FALSE(patchUnder(before, after, std::vector<std::string>{"/list/01"}).has_value());  // not an index
	CHECK_FALSE(patchUnder(before, after, std::vector<std::string>{"/list/9"}).has_value());   // past the end
	CHECK_FALSE(patchUnder(before, after, std::vector<std::string>{"/list/-"}).has_value());
}

// NOLINTEND(bugprone-unchecked-optional-access)
