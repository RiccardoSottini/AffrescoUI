/// @file
/// Sculpt on a repeat's rows (Screen::sculptRow()): a move among the rows or a removal is written in the list they
/// come from, as the app's own steps write it, never in the document; what the app computes is a request instead.

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/data/Store.hpp>

#include <doctest/doctest.h>

#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

using affresco::json;
using affresco::Panel;
using affresco::SculptOutcome;
using affresco::SculptResult;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// Notes in the state, tasks stored and ordered by their rank, steps stored without one, and words the app computes.
/// Generated test data only.
constexpr std::string_view rowsScreen = R"json({
	"format": "affrescoui-screen", "version": 2,
	"models": {
		"tasks": { "version": 1, "fields": { "title": { "type": "string" }, "rank": { "type": "integer" } },
		           "seed": [{ "id": "t1", "title": "One", "rank": 10 }, { "id": "t2", "title": "Two", "rank": 20 },
		                    { "id": "t3", "title": "Three", "rank": 30 }] },
		"steps": { "version": 1, "fields": { "title": { "type": "string" } },
		           "seed": [{ "id": "s1", "title": "Left" }, { "id": "s2", "title": "Right" }] } },
	"state": { "notes": [{ "title": "Fix login" }, { "title": "Write docs" }, { "title": "Ship" }],
	           "words": ["x", "y"] },
	"root": { "id": "root", "type": "column", "children": [
		{ "type": "column", "id": "notes", "height": 60, "children": [
			{ "type": "label", "id": "note", "repeat": { "for": "note", "in": "state.notes" },
			  "text": "{{note.title}}", "height": 20, "width": 200 }] },
		{ "type": "column", "id": "tasks", "height": 60, "children": [
			{ "type": "label", "id": "task", "repeat": { "for": "task", "in": "{{sort(data.tasks, it.rank)}}", "key": "id" },
			  "text": "{{task.title}}", "height": 20, "width": 200 }] },
		{ "type": "row", "id": "steps", "height": 20, "children": [
			{ "type": "label", "id": "step", "repeat": { "for": "step", "in": "data.steps", "key": "id" },
			  "text": "{{step.title}}", "height": 20, "width": 100 }] },
		{ "type": "column", "id": "words", "height": 40, "children": [
			{ "type": "label", "id": "word", "repeat": { "for": "w", "in": "{{map(state.words, it + '!')}}" },
			  "text": "{{w}}", "height": 20, "width": 200 }] },
		{ "type": "label", "id": "plain", "text": "Plain", "height": 20, "width": 100 }
	] }
})json";

/// A screen built in a headless window.
struct Rows {
	ManualClock clock;                                                                ///< The window's time.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(480, 480, clock); ///< Outlives the screen.
	affresco::Screen screen;                                                          ///< The screen.
	std::vector<std::string> errors;                                                  ///< What it reported.

	/// Runs Sculpt on a row (Screen::sculptRow()), which must be a repeat's row.
	/// @param row The row.
	/// @param before The row it goes before, or nullptr.
	/// @param after The row it goes after, when @p before is nullptr.
	/// @param remove Whether to take it out instead.
	/// @return What became of it.
	SculptResult sculpt(affresco::Panel& row, const affresco::Panel* before, const affresco::Panel* after,
	                    bool remove) {
		const std::optional<SculptResult> result = screen.sculptRow(row, before, after, remove);
		REQUIRE(result.has_value());
		return result.value_or(SculptResult{});
	}

	/// Builds a screen.
	/// @param text The document.
	explicit Rows(std::string_view text) : screen(affresco::Screen::fromString(text)) {
		screen.onError([this](const std::string& message) { errors.push_back(message); });
		screen.build(*window);
		settle();
	}

	/// Lets the window catch up with a change.
	void settle() {
		for(int i = 0; i < 3; ++i) {
			clock.advance(20.0);
			window->runDeferredTasks();
			window->render();
		}
	}

	/// The panels with an id, in the order of the tree.
	/// @param id The id.
	/// @return Them.
	[[nodiscard]] std::vector<Panel*> panels(std::string_view id) const {
		std::vector<Panel*> found;
		std::vector<Panel*> pending{&window->root()};
		while(!pending.empty()) {
			Panel* at = pending.back();
			pending.pop_back();
			if(at->id() == id) found.push_back(at);
			for(const std::unique_ptr<Panel>& child : std::views::reverse(at->children()))
				pending.push_back(child.get());
		}
		return found;
	}

	/// A row of a repeat, as the person's gesture has it: the part the screen finds from it.
	/// @param id The template's id.
	/// @param index The row's place.
	/// @return The part.
	[[nodiscard]] Panel& row(std::string_view id, std::size_t index) const {
		const std::vector<Panel*> found = panels(id);
		REQUIRE(index < found.size());
		Panel* part = screen.partOf(found[index]);
		REQUIRE(part == found[index]);
		return *part;
	}

	/// The titles a field of the state's list holds, in order.
	/// @param list The list's key in the state.
	/// @return The titles.
	[[nodiscard]] std::vector<std::string> titles(std::string_view list) {
		std::vector<std::string> out;
		const json notes =
		    screen.versions().state().at(std::string(list)); // held: never a loop over a temporary's member
		for(const json& item : notes) out.push_back(item.value("title", std::string()));
		return out;
	}

	/// A stored task's rank.
	/// @param id Its id.
	/// @return The rank, or null.
	[[nodiscard]] json rank(const std::string& id) {
		const std::optional<affresco::data::Record> record = screen.data().get("tasks", id);
		return record ? record->fields.value("rank", json()) : json();
	}
};

} // namespace

TEST_CASE("sculpt rows: a row of a list of the state moves in it by one set, and the document stays as written") {
	Rows rows(rowsScreen);
	const std::string document = rows.screen.documentJson();
	const int revision = rows.screen.versions().head().number;
	SculptResult result = rows.sculpt(rows.row("note", 0), nullptr, &rows.row("note", 2), false);
	CHECK(result.outcome == SculptOutcome::Landed);
	CHECK(result.request == "Sculpt: moved note 'Fix login' to place 3 (its list)");
	CHECK(rows.titles("notes") == std::vector<std::string>{"Write docs", "Ship", "Fix login"});
	CHECK(rows.screen.documentJson() == document);
	CHECK(rows.screen.versions().head().number == revision);
	rows.settle();

	result = rows.sculpt(rows.row("note", 2), &rows.row("note", 0), nullptr, false);
	CHECK(result.request == "Sculpt: moved note 'Fix login' to place 1 (its list)");
	CHECK(rows.titles("notes") == std::vector<std::string>{"Fix login", "Write docs", "Ship"});
	rows.settle();

	result = rows.sculpt(rows.row("note", 1), &rows.row("note", 2), nullptr, false);
	CHECK(result.outcome == SculptOutcome::Refused);
	CHECK(result.reason == "It stays where it was.");
	result = rows.sculpt(rows.row("note", 1), &rows.row("plain", 0), nullptr, false);
	CHECK(result.outcome == SculptOutcome::Refused);
	CHECK(result.reason.starts_with("A row of note stays among the rows of its list"));

	result = rows.sculpt(rows.row("note", 1), nullptr, nullptr, true);
	CHECK(result.request == "Sculpt: removed note 'Write docs' (its list)");
	CHECK(rows.titles("notes") == std::vector<std::string>{"Fix login", "Ship"});
	CHECK(rows.screen.documentJson() == document);
	CHECK(rows.errors.empty());
}

TEST_CASE("sculpt rows: stored records shown in their rank's order trade ranks; a removal deletes the record") {
	Rows rows(rowsScreen);
	SculptResult result = rows.sculpt(rows.row("task", 2), &rows.row("task", 0), nullptr, false);
	CHECK(result.outcome == SculptOutcome::Landed);
	CHECK(result.request == "Sculpt: moved task 'Three' to place 1 (its records)");
	CHECK(rows.rank("t3") == 10);
	CHECK(rows.rank("t1") == 20);
	CHECK(rows.rank("t2") == 30);
	rows.settle();
	CHECK(rows.panels("task").front()->id() == "task");

	result = rows.sculpt(rows.row("task", 0), nullptr, nullptr, true);
	CHECK(result.request == "Sculpt: removed task 'Three' (its records)");
	CHECK_FALSE(rows.screen.data().get("tasks", "t3").has_value());
	CHECK(rows.errors.empty());
}

TEST_CASE("sculpt rows: records without an order field, and values the app computes, are requests") {
	Rows rows(rowsScreen);
	SculptResult result = rows.sculpt(rows.row("step", 1), &rows.row("step", 0), nullptr, false);
	CHECK(result.outcome == SculptOutcome::Ask);
	CHECK(result.request == "Moved step 'Right' to place 1 (its records have no field that orders them: order, "
	                        "position, rank or index)");
	CHECK(result.picks.size() == 1u);

	result = rows.sculpt(rows.row("word", 1), &rows.row("word", 0), nullptr, false);
	CHECK(result.outcome == SculptOutcome::Ask);
	CHECK(result.request == "Moved word 'y!' to place 1 (its rows come from a value the app computes)");
	CHECK(rows.screen.versions().state()["words"] == json::array({"x", "y"}));

	CHECK_FALSE(rows.screen.sculptRow(rows.row("plain", 0), nullptr, nullptr, true).has_value()); // not a row
}

TEST_CASE("sculpt rows: after the app takes an item out of its list, a row's gesture writes the item it shows") {
	for(const std::string_view key : {R"(, "key": "id")", ""}) {
		CAPTURE(key);
		Rows rows(std::string(R"json({
			"format": "affrescoui-screen", "version": 2,
			"state": { "todos": [{ "id": "a", "title": "A" }, { "id": "b", "title": "B" }, { "id": "c", "title": "C" },
			                     { "id": "d", "title": "D" }] },
			"actions": { "drop": [{ "remove": "state.todos", "at": 0 }] },
			"root": { "id": "root", "type": "column", "children": [
				{ "type": "label", "id": "todo", "repeat": { "for": "todo", "in": "state.todos")json") +
		          std::string(key) + R"json( },
				  "text": "{{todo.title}}", "height": 20, "width": 200 }] }
		})json");
		rows.screen.runAction("drop", rows.window->root());
		rows.settle();
		REQUIRE(rows.titles("todos") == std::vector<std::string>{"B", "C", "D"});
		SculptResult result = rows.sculpt(rows.row("todo", 0), nullptr, &rows.row("todo", 1), false);
		CHECK(result.request == "Sculpt: moved todo 'B' to place 2 (its list)");
		CHECK(rows.titles("todos") == std::vector<std::string>{"C", "B", "D"});
		rows.settle();
		result = rows.sculpt(rows.row("todo", 2), nullptr, nullptr, true);
		CHECK(result.request == "Sculpt: removed todo 'D' (its list)");
		CHECK(rows.titles("todos") == std::vector<std::string>{"C", "B"});
		CHECK(rows.errors.empty());
	}
}

TEST_CASE("sculpt rows: an item that only shares a stored record's id isn't that record") {
	Rows rows(R"json({
		"format": "affrescoui-screen", "version": 2,
		"models": { "tasks": { "version": 1, "fields": { "title": { "type": "string" }, "rank": { "type": "integer" } },
		                       "seed": [{ "id": "t1", "title": "One", "rank": 10 }, { "id": "t2", "title": "Two", "rank": 20 }] } },
		"state": { "notes": [{ "id": "t1", "text": "hi" }, { "id": "t2", "text": "there" }] },
		"root": { "id": "root", "type": "column", "children": [
			{ "type": "label", "id": "note", "repeat": { "for": "note", "in": "{{map(state.notes, it)}}" },
			  "text": "{{note.text}}", "height": 20, "width": 200 }] }
	})json");
	SculptResult result = rows.sculpt(rows.row("note", 0), nullptr, nullptr, true);
	CHECK(result.outcome == SculptOutcome::Ask);
	CHECK(rows.screen.data().get("tasks", "t1").has_value());
	result = rows.sculpt(rows.row("note", 0), nullptr, &rows.row("note", 1), false);
	CHECK(result.outcome == SculptOutcome::Ask);
	CHECK(rows.rank("t1") == 10);
	CHECK(rows.rank("t2") == 20);
}

TEST_CASE("sculpt rows: a write the app refuses is reported, not thrown out of the gesture") {
	Rows rows(R"json({
		"format": "affrescoui-screen", "version": 2,
		"settings": { "theme": { "type": "string", "default": "light" } },
		"state": { "settings": { "tags": ["x", "y"] } },
		"root": { "id": "root", "type": "column", "children": [
			{ "type": "label", "id": "tag", "repeat": { "for": "tag", "in": "state.settings.tags" },
			  "text": "{{tag}}", "height": 20, "width": 200 }] }
	})json");
	std::optional<SculptResult> result;
	CHECK_NOTHROW(result = rows.screen.sculptRow(rows.row("tag", 0), nullptr, nullptr, true));
	REQUIRE(result.has_value());
	CHECK(result.value_or(SculptResult{}).outcome == SculptOutcome::Refused);
	CHECK(rows.screen.versions().state()["settings"]["tags"] == json::array({"x", "y"}));
	CHECK_FALSE(rows.errors.empty());
}
