/// @file
/// @brief An undo of a peer's run updates only what reads the places it puts back: a partial update, never a full one,
/// that verify mode (a full pass after every partial update) finds no difference with, for state values, lists, keys
/// added or removed, and records written beside them.

#include "CommandRunApp.hpp"
#include "Helpers.hpp"

#include <affresco/format/Runtime.hpp>
#include <affresco/render/Label.hpp>

#include <doctest/doctest.h>

#include <string>

using commandrun::App;
using commandrun::command;
using commandrun::json;

namespace {

/// @brief A screen whose labels read the state's values, a list, a key a run adds and the notes' records.
/// @param steps What its command does.
/// @return The document.
json undoScreen(const json& steps) {
	json document = commandrun::screen({{"n", 1}, {"list", json::array({1, 2})}, {"other", "x"}, {"far", 0}},
	                                   {{"go", command(steps)}}, {{"models", commandrun::notesModel()}});
	document["root"]["children"] = json::array(
	    {{{"type", "label"}, {"id", "n"}, {"text", "n {{state.n}}"}},
		 {{"type", "label"}, {"id", "list"}, {"text", "list {{join(state.list, ',')}}"}},
		 {{"type", "label"}, {"id", "other"}, {"text", "other {{state.other == null ? 'none' : state.other}}"}},
		 {{"type", "label"}, {"id", "fresh"}, {"text", "fresh {{state.fresh == null ? 'none' : state.fresh}}"}},
		 {{"type", "label"}, {"id", "far"}, {"text", "far {{state.far}}"}},
		 {{"type", "label"}, {"id", "notes"}, {"text", "notes {{length(data.notes)}}"}}});
	return document;
}

/// @brief An app with verify mode on.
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
	/// @brief What a label shows.
	/// @param id Its id.
	/// @return Its text.
	[[nodiscard]] std::string shown(const char* id) const {
		return dynamic_cast<affresco::Label&>(*app.window->root().findById(id)).text();
	}
};

} // namespace

TEST_CASE("format: an undo of a run updates only what reads what it puts back") {
	CheckedApp checked(undoScreen(json::array({{{"set", "state.n"}, {"to", 2}},
	                                           {{"push", "state.list"}, {"value", 3}},
	                                           {{"remove", "state.other"}},
	                                           {{"set", "state.fresh"}, {"to", "new"}},
	                                           {{"insert", "notes"}, {"value", {{"title", "a"}}}}})));
	App& app = checked.app;
	app.window->render();
	REQUIRE_FALSE(app.run("go").failed);
	app.window->render();
	CHECK(checked.shown("n") == "n 2");
	CHECK(checked.shown("list") == "list 1,2,3");
	CHECK(checked.shown("other") == "other none");
	CHECK(checked.shown("fresh") == "fresh new");
	CHECK(checked.shown("notes") == "notes 1");

	const affresco::CommandOutcome undone = app.undo(1);
	REQUIRE_FALSE(undone.refusal.has_value());
	app.window->render();
	CHECK(checked.shown("n") == "n 1");
	CHECK(checked.shown("list") == "list 1,2");
	CHECK(checked.shown("other") == "other x");
	CHECK(checked.shown("fresh") == "fresh none");
	CHECK(checked.shown("notes") == "notes 0");
	CHECK(checked.shown("far") == "far 0");
	CHECK_FALSE(app.runtime->lastUpdate().full);
	CHECK(app.errors.empty()); // verify mode found the partial updates the same as full ones
}

TEST_CASE("format: an undo of a run that changed records alone updates what reads them") {
	CheckedApp checked(undoScreen(json::array({{{"insert", "notes"}, {"value", {{"title", "a"}}}}})));
	App& app = checked.app;
	REQUIRE_FALSE(app.run("go").failed);
	app.window->render();
	CHECK(checked.shown("notes") == "notes 1");
	REQUIRE_FALSE(app.undo(1).refusal.has_value());
	app.window->render();
	CHECK(checked.shown("notes") == "notes 0");
	CHECK(checked.shown("n") == "n 1");
	CHECK(app.errors.empty());
}
