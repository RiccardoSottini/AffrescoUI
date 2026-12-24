/// @file
/// The lens layer: a collection shown through a lens is the person's own view. The document, its history, what an
/// agent reads and picks stay as written; the lens gets the live items (`lensItems`) and changes one field of one
/// item through the app's own steps and data rules (`lensSet`); a document or a revision that names either is
/// refused; Morph flies items that have an identity from where the app drew them to where the lens does.

#include "Checker.hpp"
#include "Headless.hpp"
#include "Helpers.hpp"
#include "LensNodes.hpp"
#include "LensWalk.hpp"

#include <affresco/affresco.hpp>
#include <affresco/core/ComponentLibrary.hpp>
#include <affresco/data/Store.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/intelligence/ScreenQueries.hpp>
#include <affresco/lisp/Document.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

using affresco::Action;
using affresco::json;
using affresco::Mods;
using affresco::MouseButton;
using affresco::Panel;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one throws,
// failing the test

namespace {

/// A lens for the tests: a column of the items' titles; a click changes the field `state.field` names to
/// `state.value`, as a lens's own controls would.
constexpr std::string_view listLens = R"json({
	"params": { "items": [], "map": {}, "group": null, "onSet": "" },
	"runsActions": "onSet",
	"node": { "type": "column", "padding": [8, 0, 0, 24], "children": [
		{ "type": "label", "id": "lensRow", "repeat": { "for": "it", "in": "{{items}}" },
		  "text": "{{it.title ?? it.value}}", "height": 20, "width": 200,
		  "onClick": [{ "run": "{{onSet}}",
		                "with": { "item": "{{it.__identity}}", "field": "{{state.field}}", "value": "{{state.value}}" } }] }
	] }
})json";

/// A screen with four collections: records, records grouped by an outer repeat, items of the state, and values the
/// app computes. Generated test data only.
/// @return The document.
json listsScreen() {
	json document = json::parse(R"json({
	"format": "affrescoui-screen", "version": 2,
	"permissions": { "allow": ["studio"] },
	"models": { "tasks": { "version": 1, "fields": {
		"title": { "type": "string", "required": true },
		"ref": { "type": "string", "unique": true },
		"status": { "type": "integer" },
		"due": { "type": "date" },
		"at": { "type": "dateTime" } },
		"seed": [
			{ "id": "t1", "title": "One", "ref": "A", "status": 0, "due": "2026-12-01", "at": 1796126400000 },
			{ "id": "t2", "title": "Two", "ref": "B", "status": 1, "due": "2026-12-02", "at": 1796126400000 },
			{ "id": "t3", "title": "Three", "ref": "C", "status": 1, "due": "2026-12-03", "at": 1796126400000 }] } },
	"state": { "lanes": [{ "name": "Todo" }, { "name": "Doing" }],
	           "notes": [{ "id": "n1", "title": "Hello" }, { "id": "n2", "title": "World" }],
	           "words": ["x", "y", "z"], "field": "title", "value": "Changed", "pointed": null },
	"actions": {
		"prepare": [{ "set": "state.field", "to": "{{event.field}}" }, { "set": "state.value", "to": "{{event.value}}" }],
		"addTask": [{ "insert": "tasks", "value": { "title": "Four", "ref": "D", "status": 0 } }],
		"point": [{ "pick": "node", "into": "state.pointed" }]
	},
	"root": { "id": "root", "children": [{ "id": "main", "type": "column", "fill": true, "children": [
		{ "type": "column", "id": "tasks", "height": 90, "alignSelf": "stretch", "children": [
			{ "type": "label", "id": "task", "repeat": { "for": "task", "in": "data.tasks", "key": "id" },
			  "text": "{{task.title}}", "height": 20, "width": 200 }] },
		{ "type": "row", "id": "board", "height": 90, "alignSelf": "stretch", "children": [
			{ "type": "column", "id": "lane", "repeat": { "for": "lane", "in": "state.lanes", "index": "c" }, "width": 120,
			  "children": [
				{ "type": "label", "id": "card", "text": "{{task.title}}", "height": 20, "width": 100,
				  "repeat": { "for": "task", "in": "{{filter(data.tasks, it.status == c)}}", "key": "id" } }] }] },
		{ "type": "column", "id": "notes", "height": 60, "alignSelf": "stretch", "children": [
			{ "type": "label", "id": "note", "repeat": { "for": "note", "in": "state.notes", "key": "id" },
			  "text": "{{note.title}}", "height": 20, "width": 200 }] },
		{ "type": "column", "id": "words", "height": 70, "alignSelf": "stretch", "children": [
			{ "type": "label", "id": "word", "repeat": { "for": "w", "in": "{{map(state.words, it + '!')}}" },
			  "text": "{{w}}", "height": 20, "width": 200 }] },
		{ "type": "label", "id": "pointButton", "text": "Point", "height": 20, "width": 100, "onClick": [{ "run": "point" }] }
	] }] }
})json");
	document["components"]["lens.list"] = json::parse(listLens);
	return document;
}

constexpr std::string_view tasks = "/root/children/0/children/0/children/0"; ///< The records.
constexpr std::string_view lanes = "/root/children/0/children/1/children/0"; ///< The records, grouped.
constexpr std::string_view notes = "/root/children/0/children/2/children/0"; ///< Items of the state.
constexpr std::string_view words = "/root/children/0/children/3/children/0"; ///< Values the app computes.

/// A screen in a headless window, with the errors it reports.
struct Lensed {
	ManualClock clock;                                                                ///< The window's time.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(480, 480, clock); ///< Outlives the screen.
	affresco::Screen screen;                                                          ///< The screen.
	std::vector<std::string> errors;                                                  ///< What it reported.
	int changes = 0;                                                                  ///< onLensesChanged's calls.

	/// Builds a screen.
	/// @param made The screen, loaded.
	explicit Lensed(affresco::Screen made) : screen(std::move(made)) {
		screen.onError([this](const std::string& message) { errors.push_back(message); });
		screen.onLensesChanged([this] { ++changes; });
		screen.build(*window);
		settle();
	}

	/// Shows the screen's root whatever the window's size: Flow shows its compact form below 640 wide, and these
	/// tests are about its board.
	void showRoot() {
		REQUIRE(screen.setForm("full"));
		settle();
	}

	/// Lets a morph run to its end.
	void finish() {
		for(int i = 0; i < 10; ++i) {
			clock.advance(250.0);
			window->runDeferredTasks();
			window->render();
		}
	}

	/// Lets what an event deferred happen, and draws.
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

	/// Clicks a panel's middle.
	/// @param target The panel.
	void click(const Panel* target) {
		REQUIRE(target);
		const affresco::Rect& frame = target->frame();
		const affresco::Vec2 at{(frame.left + frame.right) / 2.0f, (frame.top + frame.bottom) / 2.0f};
		window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, at});
		window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, at});
		settle();
	}

	/// Has the lens change a field of the n-th item it shows.
	/// @param n The item.
	/// @param field The field.
	/// @param value The value.
	void change(std::size_t n, std::string_view field, const json& value) {
		screen.runAction("prepare", window->root(), json{{"field", field}, {"value", value}}.dump());
		settle();
		const std::vector<Panel*> rows = panels("lensRow");
		REQUIRE(n < rows.size());
		click(rows[n]);
	}

	/// The screen's state.
	/// @return It.
	[[nodiscard]] json state() const { return json::parse(screen.stateJson()); }
};

/// A field of a stored record, or null.
/// @param store The store.
/// @param id The record, in "tasks".
/// @param field The field.
/// @return Its value.
json taskField(const affresco::data::Store& store, const std::string& id, const std::string& field) {
	const std::optional<affresco::data::Record> record = store.get("tasks", id);
	return record ? record->fields.value(field, json()) : json();
}

/// The installed library with one more component, `lens.list`, while it lives: Flow defines no lens of its own.
class LensLibrary final : public affresco::ComponentLibrary {
public:
	LensLibrary() : stock_(affresco::componentLibrary()) {
		if(stock_) all_ = stock_->components();
		all_["lens.list"] = lens_;
		affresco::installComponentLibrary(this);
	}
	LensLibrary(const LensLibrary&) = delete;            ///< Installed once.
	LensLibrary& operator=(const LensLibrary&) = delete; ///< Installed once.
	LensLibrary(LensLibrary&&) = delete;                 ///< Installed by its address.
	LensLibrary& operator=(LensLibrary&&) = delete;      ///< Installed by its address.
	/// Installs the library it found again.
	~LensLibrary() override { affresco::installComponentLibrary(stock_); }

	/// The component of a name: `lens.list`, or the stock library's.
	/// @param name The component's name.
	/// @return It, or nullptr if there is none.
	[[nodiscard]] const json* component(std::string_view name) const override {
		if(name == "lens.list") return &lens_;
		return stock_ ? stock_->component(name) : nullptr;
	}
	/// Every component: the stock library's and `lens.list`.
	/// @return Them, by name.
	[[nodiscard]] const json& components() const override { return all_; }
	/// The stock library's tokens.
	/// @return Them, or an empty object.
	[[nodiscard]] const json& tokens() const override { return stock_ ? stock_->tokens() : none_; }
	/// The stock library's token defaults.
	/// @param themed true: each colour with its light and dark variants; false: the dark values alone.
	/// @return Them, or an empty object.
	[[nodiscard]] const json& tokenDefaults(bool themed) const override {
		return stock_ ? stock_->tokenDefaults(themed) : none_;
	}

private:
	const affresco::ComponentLibrary* stock_ = nullptr; ///< The library installed before.
	json lens_ = json::parse(listLens);                 ///< The lens.
	json all_ = json::object();                         ///< Every component.
	json none_ = json::object();                        ///< No tokens.
};

/// Flow's columns of cards, in its JSON or its Lisp notation.
constexpr std::string_view flowColumns = "/root/children/2/children/0/children/3/children/0";

/// Flow, loaded.
/// @param notation "json" or "lisp".
/// @param folder Where it keeps its files.
/// @return The screen.
affresco::Screen flow(const std::string& notation, const std::filesystem::path& folder) {
	const std::filesystem::path path =
	    std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "flow" / notation / ("index.screen." + notation);
	return affresco::Screen::fromFile(path, folder, affresco::Screen::History::InMemory);
}

/// A folder of its own, removed when it goes.
struct Folder {
	Folder() = default;                        ///< A folder named after this object.
	Folder(const Folder&) = delete;            ///< One folder, removed once.
	Folder& operator=(const Folder&) = delete; ///< One folder, removed once.
	Folder(Folder&&) = delete;                 ///< It stays where its path names it.
	Folder& operator=(Folder&&) = delete;      ///< It stays where its path names it.
	/// Removes it.
	~Folder() {
		std::error_code ignored;
		std::filesystem::remove_all(path, ignored);
	}
	std::filesystem::path path =
	    std::filesystem::temp_directory_path() /
	    ("affrescoui-lenses-" + std::to_string(reinterpret_cast<std::uintptr_t>(this))); ///< It.
};

} // namespace

TEST_CASE("lenses: set and cleared, the document, its history and what agents read stay as written") {
	Lensed lensed(affresco::Screen::fromString(listsScreen().dump()));
	const std::string document = lensed.screen.documentJson();
	const int head = lensed.screen.versions().head().number;
	const std::size_t commits = lensed.screen.versions().log().size();
	CHECK(lensed.panels("task").size() == 3u);

	CHECK(lensed.screen.setLens(tasks, "lens.list"));
	lensed.settle();
	CHECK(lensed.changes == 1);
	REQUIRE(lensed.screen.lenses().size() == 1u);
	CHECK(lensed.screen.lenses().front().address == tasks);
	CHECK(lensed.screen.lenses().front().lens == "lens.list");
	CHECK(lensed.panels("task").size() == 1u); // the lens, under the collection's id
	CHECK(lensed.panels("lensRow").size() == 3u);
	CHECK(lensed.panels("tasks").size() == 1u); // its parent is as written
	CHECK(lensed.screen.documentJson() == document);
	CHECK(lensed.screen.versions().head().number == head);
	CHECK(lensed.screen.versions().log().size() == commits);
	const json source = lensed.screen.source("#task");
	CHECK(source["text"].get<std::string>().find("task.title") != std::string::npos);
	CHECK(source["text"].get<std::string>().find("lens") == std::string::npos);
	CHECK(lensed.errors.empty());

	const std::string saved = lensed.screen.lensesJson();
	CHECK(json::parse(saved)["lenses"].size() == 1u);
	CHECK(lensed.screen.setLens(tasks, ""));
	lensed.settle();
	CHECK(lensed.changes == 2);
	CHECK(lensed.screen.lenses().empty());
	CHECK(lensed.panels("task").size() == 3u);
	CHECK(lensed.panels("lensRow").empty());
	CHECK_FALSE(lensed.screen.setLens(tasks, "")); // nothing to clear
	CHECK(lensed.changes == 2);

	// Restored from what was saved: what no longer is, or never was, is left out
	json kept = json::parse(saved);
	kept["lenses"].push_back({{"address", "/root/children/9"}, {"lens", "lens.list"}, {"mapping", json::object()}});
	kept["lenses"].push_back({{"address", notes}, {"lens", "lens.nothing"}, {"mapping", json::object()}});
	kept["lenses"].push_back("junk");
	CHECK(lensed.screen.restoreLenses(kept.dump()) == 1u);
	CHECK(lensed.screen.lenses().size() == 1u);
	CHECK(lensed.screen.restoreLenses("not json") == 0u);
	CHECK(lensed.screen.restoreLenses(std::string(std::size_t{70} * 1024U, ' ')) == 0u);
	CHECK(lensed.screen.documentJson() == document);
}

TEST_CASE("lenses: a preview hides a lens and keeps it; an accepted change follows its collection by id, or drops it") {
	json document = listsScreen();
	document["permissions"]["reviewers"] = {"studio"};
	Lensed lensed(affresco::Screen::fromString(document.dump()));
	REQUIRE(lensed.screen.setLens(tasks, "lens.list"));
	lensed.settle();
	const int chosen = lensed.changes;
	const auto propose = [&](const json& patch) {
		const affresco::RevisionResult result =
		    lensed.screen.submitRevision(json{{"author", "agent"}, {"message", "Change"}, {"patch", patch}}.dump());
		REQUIRE(result.status == affresco::RevisionStatus::Proposed);
		return result;
	};

	// Previewed, a proposal that removes the list (the board's lanes come to its address) hides the lens, and only that
	const affresco::RevisionResult removing =
	    propose(json::array({{{"op", "remove"}, {"path", "/root/children/0/children/0"}}}));
	CHECK_FALSE(lensed.screen.versions().preview(removing.proposal).has_value());
	lensed.settle();
	CHECK(lensed.panels("lensRow").empty());
	CHECK(lensed.panels("lane").size() == 2u); // as written, never through the list's lens
	CHECK(lensed.screen.lenses().size() == 1u);
	CHECK(lensed.changes == chosen); // nothing for the host to save
	lensed.screen.versions().endPreview();
	lensed.settle();
	CHECK(lensed.panels("lensRow").size() == 3u); // shown again
	CHECK(lensed.changes == chosen);

	// Accepted, a node inserted above moves the list: the lens follows it by its id
	std::string error;
	REQUIRE(lensed.screen.applyRevision(
	    json{
	        {"author", "studio"},
	        {"patch", json::array({{{"op", "add"},
			                        {"path", "/root/children/0/children/0"},
			                        {"value", {{"type", "label"}, {"id", "intro"}, {"text", "Hi"}, {"height", 20}}}}})}}
	        .dump(),
	    &error));
	lensed.settle();
	REQUIRE(lensed.screen.lenses().size() == 1u);
	CHECK(lensed.screen.lenses().front().address == "/root/children/0/children/1/children/0");
	CHECK(lensed.panels("lensRow").size() == 3u);
	CHECK(lensed.changes == chosen + 1);

	// Accepted, removing the list drops its lens: the lanes now at an address it had are never shown through it
	const affresco::RevisionResult gone =
	    propose(json::array({{{"op", "remove"}, {"path", "/root/children/0/children/1"}}}));
	REQUIRE(lensed.screen.acceptProposal(gone.proposal, gone.commit, &error));
	lensed.settle();
	CHECK(lensed.screen.lenses().empty());
	CHECK(lensed.panels("lensRow").empty());
	CHECK(lensed.panels("lane").size() == 2u);
	CHECK(lensed.changes == chosen + 2);
	CHECK(lensed.errors.empty());
}

TEST_CASE("lenses: a lens never follows its collection into another's rows: it is dropped there") {
	Lensed lensed(affresco::Screen::fromString(listsScreen().dump()));
	REQUIRE(lensed.screen.setLens(tasks, "lens.list"));
	lensed.settle();
	std::string error;
	REQUIRE(lensed.screen.applyRevision(json{{"author", "agent"},
	                                         {"patch", json::array({{{"op", "move"},
	                                                                 {"from", std::string(tasks)},
	                                                                 {"path", std::string(lanes) + "/children/1"}}})}}
	                                        .dump(),
	                                    &error));
	lensed.settle();
	CHECK(lensed.screen.lenses().empty());
	CHECK(lensed.panels("lensRow").empty());
	CHECK(lensed.panels("task").size() == 6u); // all three in each lane, as written
	CHECK(lensed.errors.empty());
}

TEST_CASE("lenses: a place each item computes from its repeat goes with the items, not to the lens") {
	json document = listsScreen();
	json& marks = document["root"]["children"][0]["children"][3];
	marks["type"] = "stack"; // the items placed by anchors that read the repeat's item and index
	marks["children"][0]["anchors"] = {{"left", 0}, {"top", "{{20 * i + (w == 'y!' ? 1 : 0)}}"}};
	marks["children"][0]["repeat"]["index"] = "i";
	Lensed lensed(affresco::Screen::fromString(document.dump()));
	REQUIRE(lensed.panels("word").size() == 3u);
	REQUIRE(lensed.screen.setLens(words, "lens.list"));
	lensed.settle();
	CHECK(lensed.errors.empty());
	CHECK(lensed.panels("lensRow").size() == 3u);
	REQUIRE(lensed.screen.setLens(words, ""));
	lensed.settle();
	CHECK(lensed.panels("word").size() == 3u);
}

TEST_CASE("lenses: a lens over a grid's items takes the whole grid, not the first item's cell") {
	json document = listsScreen();
	json& notesGrid = document["root"]["children"][0]["children"][2];
	notesGrid["type"] = "grid"; // two cells a row, each note in the next free one
	notesGrid["columns"] = 2;
	Lensed lensed(affresco::Screen::fromString(document.dump()));
	REQUIRE(lensed.panels("note").size() == 2u);
	const affresco::Rect grid = lensed.panels("notes").front()->bounds();
	CHECK(lensed.panels("note").front()->bounds().right < grid.right); // as written, a note takes one cell
	REQUIRE(lensed.screen.setLens(notes, "lens.list"));
	lensed.settle();
	CHECK(lensed.errors.empty());
	CHECK(lensed.panels("lensRow").size() == 2u);
	const std::vector<Panel*> shown = lensed.panels("note"); // the lens keeps the id of the node it replaces
	REQUIRE(shown.size() == 1u);
	CHECK(shown.front()->bounds() == grid);
	REQUIRE(lensed.screen.setLens(notes, ""));
	lensed.settle();
	CHECK(lensed.panels("note").size() == 2u);
}

TEST_CASE("lenses: a lens over a grid takes its columns, however the grid counts them") {
	for(const json& columns : {json("{{1 + 1}}"), json::array({"1fr", "1fr"}), json::array({"auto", "auto"})}) {
		CAPTURE(columns.dump());
		json document = listsScreen();
		json& notesGrid = document["root"]["children"][0]["children"][2];
		notesGrid["type"] = "grid";
		notesGrid["columns"] = columns;
		Lensed lensed(affresco::Screen::fromString(document.dump()));
		REQUIRE(lensed.screen.setLens(notes, "lens.list"));
		lensed.settle();
		CHECK(lensed.errors.empty());
		const std::vector<Panel*> shown = lensed.panels("note");
		REQUIRE(shown.size() == 1u);
		const affresco::Rect grid = lensed.panels("notes").front()->bounds(); // auto tracks fit what they hold
		CHECK(shown.front()->bounds().left == grid.left);
		CHECK(shown.front()->bounds().right == grid.right); // no columns of its own past the grid's
	}
}

TEST_CASE("lenses: a lens over a column's items stretched across by anchors takes the column's height too") {
	json document = listsScreen();
	document["root"]["children"][0]["children"][2]["children"][0]["anchors"] = {{"left", 0}, {"right", 0}};
	Lensed lensed(affresco::Screen::fromString(document.dump()));
	const affresco::Rect column = lensed.panels("notes").front()->bounds();
	CHECK(lensed.panels("note").front()->bounds().right == column.right); // as written, each note spans the column
	REQUIRE(lensed.screen.setLens(notes, "lens.list"));
	lensed.settle();
	CHECK(lensed.errors.empty());
	const std::vector<Panel*> shown = lensed.panels("note");
	REQUIRE(shown.size() == 1u);
	CHECK(shown.front()->bounds() == column); // across by its anchors, along by growing
	REQUIRE(lensed.screen.setLens(notes, ""));
	lensed.settle();
	CHECK(lensed.panels("note").size() == 2u);
}

TEST_CASE("lenses: a lens that takes a today is given the screen's state.today, and none where it keeps none") {
	const json datedLens = json::parse(R"json({
		"params": { "items": [], "map": {}, "group": null, "onSet": "", "today": null },
		"node": { "type": "label", "text": "{{today ?? 'none'}}", "height": 20, "width": 200 }
	})json");
	const auto dayShown = [&](const json& state) {
		json document = listsScreen();
		document["components"]["lens.dated"] = datedLens;
		document["state"].update(state);
		Lensed lensed(affresco::Screen::fromString(document.dump()));
		REQUIRE(lensed.screen.setLens(tasks, "lens.dated"));
		lensed.settle();
		CHECK(lensed.errors.empty());
		const std::vector<Panel*> shown = lensed.panels("task"); // the lens keeps the id of the node it replaces
		REQUIRE(shown.size() == 1u);
		const auto* label = dynamic_cast<affresco::Label*>(shown.front());
		REQUIRE(label != nullptr);
		return label->text();
	};
	CHECK(dayShown({{"today", "2026-03-16"}}) == "2026-03-16"); // a screen that renders the same every day
	CHECK(dayShown(json::object()) == "none");                  // the lens falls back to the local date itself
}

TEST_CASE("lenses: what a lens is refused") {
	Lensed lensed(affresco::Screen::fromString(listsScreen().dump()));
	CHECK_FALSE(lensed.screen.setLens("/root/children/0/children/0", "lens.list")); // no repeat
	CHECK_FALSE(lensed.screen.setLens("state.cards", "lens.list"));                 // not an address
	CHECK_FALSE(lensed.screen.setLens(tasks, "list"));                              // not a lens
	CHECK_FALSE(lensed.screen.setLens(tasks, "lens.nothing"));                      // no such lens
	CHECK_FALSE(lensed.screen.setLens(tasks, "lens.list", {{"colour", "title"}}));  // no such role
	CHECK_FALSE(lensed.screen.setLens(tasks, "lens.list", {{"title", "nothing"}})); // no such field
	CHECK_FALSE(lensed.screen.setLens(tasks, "lens.list", json::array()));
	CHECK(lensed.screen.setLens(tasks, "lens.list", {{"title", "ref"}}));
	CHECK(lensed.screen.lenses().front().mapping == json{{"title", "ref"}});
	CHECK(lensed.changes == 1);
}

TEST_CASE("lenses: a list that is a screen's or an overlay's own node takes a lens, and keeps it through a revision") {
	// Regression: its address ends in the screen's name, not an index, and reading a run's place from it threw
	json items = json::array();
	for(const char* title : {"One", "Two", "Three"}) items.push_back({{"id", title}, {"title", title}});
	for(const char* trees : {"screens", "overlays"}) {
		CAPTURE(trees);
		const json list = {
		    {"type", "list"}, {"id", "list"}, {"items", "{{state.items}}"}, {"width", 100}, {"height", 100}};
		const json document = {{"version", 1},
		                       {"state", {{"items", items}, {"seen", 0}}},
		                       {"root", {{"type", "column"}, {"id", "root"}}},
		                       {trees, {{"main", list}}}};
		Lensed lensed(affresco::Screen::fromString(document.dump()));
		const std::string address = std::string("/") + trees + "/main";
		CHECK(lensed.screen.setLens(address, "lens.table"));
		lensed.settle();
		const affresco::RevisionResult result = lensed.screen.submitRevision(
		    json{{"author", "agent"},
			     {"message", "Change"},
			     {"patch", json::array({{{"op", "replace"}, {"path", "/state/seen"}, {"value", 1}}})}}
		        .dump());
		CHECK(result.status == affresco::RevisionStatus::Applied);
		lensed.settle();
		REQUIRE(lensed.screen.lenses().size() == 1u);
		CHECK(lensed.screen.lenses().front().address == address);
		CHECK(lensed.errors.empty());
	}
}

TEST_CASE("lenses: only a node of the document's own trees, never the state, a component or a quote") {
	json document = listsScreen();
	document["state"]["box"] = {{"type", "column"}, {"children", {{{"repeat", {{"for", "x"}, {"in", "{{[1]}}"}}}}}}};
	document["components"]["tasksList"] = {{"node", document["root"]["children"][0]["children"][0]}};
	document["components"]["tasksList"]["node"]["id"] = "moreTasks";
	document["root"]["children"][0]["children"][1] = {{"use", "tasksList"}}; // the tasks again, in an instance
	document["overlays"]["o'x"] = {{"type", "column"}, {"children", {document["root"]["children"][0]["children"][2]}}};
	Lensed lensed(affresco::Screen::fromString(document.dump()));
	CHECK_FALSE(lensed.screen.setLens("/state/box/children/0", "lens.list"));                  // the state
	CHECK_FALSE(lensed.screen.setLens("/components/tasksList/node/children/0", "lens.list"));  // a component
	CHECK_FALSE(lensed.screen.setLens("/overlays/o'x/children/0", "lens.list"));               // ends the lens's quote
	CHECK_FALSE(lensed.screen.setLens("/root/children/0/children/1/children/0", "lens.list")); // in the instance
	CHECK(lensed.screen.lenses().empty());
	CHECK(lensed.errors.empty());

	// The host offers lenses only where one can be chosen: never on a collection inside a component's instance
	const std::vector<affresco::format::Collection> all = lensed.screen.collections();
	CHECK(
	    std::ranges::any_of(all, [](const auto& c) { return c.address == "/root/children/0/children/1/children/0"; }));
	const std::vector<Panel*> inInstance = lensed.panels("task");
	REQUIRE(inInstance.size() == 6u); // three in the screen's own list, three in the instance
	const std::optional<affresco::format::Collection> own = lensed.screen.collectionAt(*inInstance.front());
	REQUIRE(own);
	CHECK(own->address == tasks);
	CHECK_FALSE(lensed.screen.collectionAt(*inInstance.back()));
}

TEST_CASE("lenses: a lens the screen can't build leaves the collection as it was shown") {
	json document = listsScreen();
	document["components"]["lens.broken"] = {{"params", {{"items", json::array()}, {"map", json::object()}}},
	                                         {"node", {{"type", "column"}, {"use", "nothing.here"}}}};
	Lensed lensed(affresco::Screen::fromString(document.dump()));
	CHECK_FALSE(lensed.screen.setLens(tasks, "lens.broken"));
	CHECK(lensed.screen.lenses().empty());
	lensed.settle();
	CHECK(lensed.panels("task").size() == 3u);
	REQUIRE(lensed.screen.setLens(tasks, "lens.list"));
	CHECK_FALSE(lensed.screen.setLens(tasks, "lens.broken"));
	REQUIRE(lensed.screen.lenses().size() == 1u);
	CHECK(lensed.screen.lenses().front().lens == "lens.list");
}

TEST_CASE("lenses: a role the shape computes is evaluated per item, shown and never written; roles come title first") {
	json document = listsScreen();
	document["root"]["children"][0]["children"][0]["children"][0]["shape"] = {
	    {"image", "{{'covers/' + it.ref + '.svg'}}"}};
	document["components"]["lens.cards"] = json::parse(R"json({
		"params": { "items": [], "map": {}, "group": null, "onSet": "" },
		"node": { "type": "column", "children": [
			{ "type": "label", "id": "roleOrder", "text": "{{join(keys(map), ',')}}", "height": 20, "width": 400 },
			{ "type": "label", "id": "cover", "repeat": { "for": "it", "in": "{{items}}" },
			  "text": "{{it[map.image] ?? 'none'}}", "height": 20, "width": 200 }
		] }
	})json");
	Lensed lensed(affresco::Screen::fromString(document.dump()));
	REQUIRE(lensed.screen.setLens(tasks, "lens.cards")); // the computed image is the cards'
	lensed.settle();
	CHECK(lensed.errors.empty());
	std::vector<std::string> covers;
	for(const Panel* cover : lensed.panels("cover"))
		covers.push_back(dynamic_cast<const affresco::Label&>(*cover).text());
	CHECK(covers == std::vector<std::string>{"covers/A.svg", "covers/B.svg", "covers/C.svg"});
	const std::vector<Panel*> order = lensed.panels("roleOrder");
	REQUIRE(order.size() == 1u);
	CHECK(dynamic_cast<const affresco::Label&>(*order.front()).text().starts_with("title,"));

	REQUIRE(lensed.screen.setLens(tasks, "lens.list")); // a computed role is the app's: the lens never writes it
	lensed.settle();
	lensed.change(0, "__image", "x");
	CHECK(lensed.errors.size() == 1u);
}

TEST_CASE("lenses: what a collection's shape computes runs within a work budget, so a lens on it is refused") {
	json document = listsScreen();
	document["root"]["children"][0]["children"][0]["children"][0]["shape"] = {
	    {"image", "{{count(map(range(10000), count(map(range(10000), it))))}}"}}; // 10^8 operations an item
	Lensed lensed(affresco::Screen::fromString(document.dump()));
	const auto started = std::chrono::steady_clock::now();
	CHECK_FALSE(lensed.screen.setLens(tasks, "lens.list"));
	lensed.settle();
	CHECK(std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count() < affresco::test::timeLimit(10));
	CHECK(lensed.screen.lenses().empty());
	CHECK(lensed.panels("task").size() == 3u); // the collection as it was shown
}

TEST_CASE("lenses: the collections written out node by node are found in a time that grows with the list, not faster") {
	// Regression: each run of like siblings read the whole list's runs again; 6000 of them in runs of 3 took seconds
	json children = json::array();
	for(int i = 0; i < 6000; ++i) {
		json inner = {{"type", "label"}, {"text", "Item"}};
		inner[(i / 3) % 2 != 0 ? "color" : "align"] = (i / 3) % 2 != 0 ? "#ffffff" : "start";
		children.push_back({{"type", "column"},
		                    {"id", "item" + std::to_string(i)},
		                    {"width", 10},
		                    {"height", 2},
		                    {"children", json::array({inner})}});
	}
	const json document = {{"version", 1}, {"root", {{"type", "column"}, {"id", "root"}, {"children", children}}}};
	const Lensed lensed(affresco::Screen::fromString(document.dump()));
	const auto started = std::chrono::steady_clock::now();
	static_cast<void>(lensed.screen.collections());
	const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
	CHECK(took < affresco::test::timeLimit(1));
	CHECK(lensed.errors.empty());
}

TEST_CASE("lenses: the items follow the data, and a lens writes one field through the app's update") {
	Lensed lensed(affresco::Screen::fromString(listsScreen().dump()));
	REQUIRE(lensed.screen.setLens(tasks, "lens.list"));
	lensed.settle();
	REQUIRE(lensed.panels("lensRow").size() == 3u);
	lensed.screen.runAction("addTask", lensed.window->root());
	lensed.settle();
	CHECK(lensed.panels("lensRow").size() == 4u);

	const affresco::data::Store& store = lensed.screen.data();
	const std::string document = lensed.screen.documentJson();
	lensed.change(0, "title", "Changed");
	CHECK(taskField(store, "t1", "title") == "Changed");
	CHECK(taskField(store, "t1", "ref") == "A"); // one field only
	CHECK(lensed.errors.empty());
	CHECK(lensed.screen.documentJson() == document);

	lensed.change(0, "ref", "B"); // the data rule: unique
	CHECK(taskField(store, "t1", "ref") == "A");
	CHECK(lensed.errors.size() == 1u);
	lensed.change(0, "status", "high"); // not of the field's type
	CHECK(taskField(store, "t1", "status") == 0);
	CHECK(lensed.errors.size() == 2u);
	lensed.change(0, "id", "t9"); // never a record's own fields
	CHECK(taskField(store, "t1", "title") == "Changed");
	CHECK(lensed.errors.size() == 3u);
	lensed.change(0, "at", "2026-12-24"); // a date for a dateTime keeps the time of day
	const json at = taskField(store, "t1", "at");
	REQUIRE(at.is_number_integer());
	CHECK(at.get<std::int64_t>() % 86400000 == 1796126400000 % 86400000); // noon
	CHECK(at.get<std::int64_t>() / 86400000 == (1796126400000 / 86400000) + 23);
	// A number typed as a text, as a table sends it for an item without the field, is read as the model's number
	lensed.change(0, "status", "2");
	CHECK(taskField(store, "t1", "status") == 2);
	lensed.change(0, "status", "2.5"); // not whole
	CHECK(taskField(store, "t1", "status") == 2);
	CHECK(lensed.errors.size() == 4u);
}

TEST_CASE("lenses: a record is written in its own collection, never another that holds its id") {
	json document = listsScreen(); // ids count from "1" in each collection: two can hold the same one
	document["models"]["archive"] = {{"version", 1},
	                                 {"fields", {{"title", {{"type", "string"}}}}},
	                                 {"seed", json::array({{{"id", "t1"}, {"title", "Kept"}}})}};
	document["models"]["zarchive"] = document["models"]["archive"]; // after "tasks" too, in either order
	Lensed lensed(affresco::Screen::fromString(document.dump()));
	REQUIRE(lensed.screen.setLens(tasks, "lens.list"));
	lensed.settle();
	const affresco::data::Store& store = lensed.screen.data();
	lensed.change(0, "title", "Changed");
	for(const char* const other : {"archive", "zarchive"}) {
		const std::optional<affresco::data::Record> kept = store.get(other, "t1");
		REQUIRE(kept);
		CHECK(kept->fields["title"] == "Kept");
	}
	CHECK(taskField(store, "t1", "title") == "One"); // which collection it is, nothing tells: refused
	CHECK(lensed.errors.size() == 1u);

	document["models"].erase("zarchive");
	document["models"]["archive"]["seed"][0]["id"] = "t2"; // one other collection holds t2, a record of its own
	document["models"]["tasks"]["seed"].erase(1);          // and the tasks don't
	document["root"]["children"][0]["children"][0]["children"][0]["repeat"]["in"] =
	    "{{concat(data.tasks, [{id: 't2', title: 'Two'}])}}"; // an item the app makes, with the other's id
	Lensed made(affresco::Screen::fromString(document.dump()));
	REQUIRE(made.screen.setLens(tasks, "lens.list"));
	made.settle();
	REQUIRE(made.panels("lensRow").size() == 3u);
	made.change(2, "title", "Changed");
	const std::optional<affresco::data::Record> kept = made.screen.data().get("archive", "t2");
	REQUIRE(kept);
	CHECK(kept->fields["title"] == "Kept"); // it isn't that record: its title differs
	CHECK(made.errors.size() == 1u);
}

TEST_CASE("lenses: grouped records move between groups by the field that holds their group") {
	Lensed lensed(affresco::Screen::fromString(listsScreen().dump()));
	REQUIRE(lensed.screen.setLens(lanes, "lens.list"));
	lensed.settle();
	REQUIRE(lensed.panels("lensRow").size() == 3u);
	CHECK(lensed.panels("lane").size() == 1u); // the lens, under the collection's id
	lensed.change(1, "__group", 0);            // the second item, t2, to the first group
	CHECK(taskField(lensed.screen.data(), "t2", "status") == 0);
	CHECK(lensed.errors.empty());
}

TEST_CASE("lenses: items of the state are set where they lie; what the app computes is refused") {
	Lensed lensed(affresco::Screen::fromString(listsScreen().dump()));
	REQUIRE(lensed.screen.setLens(notes, "lens.list"));
	lensed.settle();
	lensed.change(1, "title", "Changed");
	CHECK(lensed.state()["notes"][1]["title"] == "Changed");
	CHECK(lensed.state()["notes"][0]["title"] == "Hello");
	CHECK(lensed.errors.empty());

	REQUIRE(lensed.screen.setLens(notes, ""));
	REQUIRE(lensed.screen.setLens(words, "lens.list"));
	lensed.settle();
	REQUIRE(lensed.panels("lensRow").size() == 3u);
	lensed.change(0, "value", "changed");
	CHECK(lensed.state()["words"] == json{"x", "y", "z"});
	CHECK(lensed.errors.size() == 1u);
}

TEST_CASE("lenses: a pick inside a lens tells the collection as written, the item and the lens") {
	Lensed lensed(affresco::Screen::fromString(listsScreen().dump()));
	REQUIRE(lensed.screen.setLens(tasks, "lens.list"));
	lensed.settle();
	lensed.click(lensed.panels("pointButton").front());
	REQUIRE(lensed.window->picking());
	lensed.click(lensed.panels("lensRow").at(1));
	const json pointed = lensed.state()["pointed"];
	CHECK(pointed["node"] == "#task");
	CHECK(pointed["pointer"] == std::string(tasks));
	CHECK(pointed["type"] == "label");
	CHECK(pointed["lens"] == "lens.list");
	CHECK(pointed["item"] == "t2");
	CHECK(pointed["exact"] == false);
	CHECK(pointed.dump().find("lensRow") == std::string::npos);
}

TEST_CASE("lenses: a document, a program or a revision that names the layer's own is refused") {
	const affresco::format::Rules rules;
	json items = listsScreen();
	items["root"]["children"][0]["children"][0]["children"][0]["text"] = "{{length(lensItems('/root'))}}";
	CHECK_THROWS_WITH_AS(rules.validate(items), doctest::Contains("lensItems"), affresco::DocumentError);
	json set = listsScreen();
	set["root"]["children"][0]["children"][4]["onClick"] = "lensSet";
	CHECK_THROWS_WITH_AS(rules.validate(set), doctest::Contains("lensSet"), affresco::DocumentError);
	json action = listsScreen();
	action["actions"]["lensSet"] = json::array();
	CHECK_THROWS_WITH_AS(rules.validate(action), doctest::Contains("lensSet"), affresco::DocumentError);
	const auto found = affresco::format::check(items, items["state"], {});
	REQUIRE(found);
	bool named = false;
	for(const affresco::format::Finding& finding : found.value_or(std::vector<affresco::format::Finding>()))
		named = named || finding.problem.contains("lensItems");
	CHECK(named);
	CHECK(rules.findings(listsScreen(), listsScreen()["state"]).empty());
	const auto clean = affresco::format::check(listsScreen(), listsScreen()["state"], {}); // a lens of its own
	REQUIRE(clean);
	CHECK(clean->empty());

	constexpr std::string_view program = R"((ns lensed.index)

(defstate cards [{:name "One" :id "a"}])

(defscreen main "A column of cards."
  (column#cards
    (label :text ~(str (length (lensItems "/root"))))))
)";
	const json built = affresco::lisp::buildDocument(affresco::lisp::readDocument(program, "index.screen.lisp"));
	CHECK_THROWS_WITH_AS(rules.validate(built), doctest::Contains("lensItems"), affresco::DocumentError);

	affresco::Screen screen = affresco::Screen::fromString(listsScreen().dump());
	const std::string document = screen.documentJson();
	std::string error;
	CHECK_FALSE(screen.applyRevision(
	    json{{"author", "agent"}, {"set", {{"#task/text", "{{lensItems('/root')}}"}}}}.dump(), &error));
	CHECK(error.find("lensItems") != std::string::npos);
	CHECK_FALSE(screen.applyRevision(json{{"author", "agent"}, {"set", {{"#pointButton/onClick", "lensSet"}}}}.dump(),
	                                 &error)); // an action no document declares
	CHECK_FALSE(screen.applyRevision(
	    json{{"author", "agent"}, {"add", {{"/actions/lensSet", json::array({{{"set", "state.value"}, {"to", 1}}})}}}}
	        .dump(),
	    &error));
	CHECK(error.find("lensSet") != std::string::npos);
	CHECK(screen.documentJson() == document);
	CHECK(screen.applyRevision(json{{"author", "agent"}, {"set", {{"#task/text", "lensSets {{task.title}}"}}}}.dump(),
	                           &error)); // a word that only starts like one is not one
}

TEST_CASE("lenses: a document can't define the kit's own lens or its header, shown as the one a person chose") {
	affresco::Screen screen = affresco::Screen::fromString(listsScreen().dump()); // installs the kit
	const affresco::format::Rules rules;
	json table = listsScreen();
	table["components"]["lens.table"] = table["components"]["lens.list"]; // its own, writing through lensSet
	CHECK_THROWS_WITH_AS(rules.validate(table), doctest::Contains("components.lens.table"), affresco::DocumentError);
	CHECK_NOTHROW(rules.validate(listsScreen())); // a lens of its own name, which the kit doesn't have
	json header = listsScreen(); // the header every lens of the kit shows, the person's filter in it
	header["components"]["lensHeader"] = {{"node", {{"type", "label"}, {"text", "Not the kit's"}}}};
	CHECK_THROWS_WITH_AS(rules.validate(header), doctest::Contains("components.lensHeader"), affresco::DocumentError);
	std::string error;
	CHECK_FALSE(screen.applyRevision(
	    json{{"author", "agent"},
		     {"add", {{"/components/lens.board", {{"node", {{"type", "label"}, {"text", "Not the kit's"}}}}}}}}
	        .dump(),
	    &error));
	CHECK(error.find("lens.board") != std::string::npos);
	CHECK(screen.setLens(tasks, "lens.table"));
	CHECK(screen.lenses().front().lens == "lens.table");
}

TEST_CASE("lenses: Morph flies the items that have an identity, and only those") {
	Lensed lensed(affresco::Screen::fromString(listsScreen().dump()));
	lensed.window->morph().setEnabled(true);
	std::uint64_t movers = lensed.window->morph().statistics().movers;
	REQUIRE(lensed.screen.setLens(tasks, "lens.list"));
	lensed.finish();
	CHECK(lensed.window->morph().statistics().movers >= movers + 3U); // each record, to where the lens draws it

	movers = lensed.window->morph().statistics().movers;
	const std::uint64_t exits = lensed.window->morph().statistics().exits;
	REQUIRE(lensed.screen.setLens(words, "lens.list"));
	lensed.finish();
	CHECK(lensed.window->morph().statistics().movers == movers); // values with no identity: no item flies
	CHECK(lensed.window->morph().statistics().exits >= exits + 3U);
}

TEST_CASE("lenses: Flow's cards, in JSON and in Lisp, seen through a lens the same way, and flying") {
	std::vector<std::size_t> rows;
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		const Folder folder;
		Lensed lensed(flow(notation, folder.path));
		lensed.showRoot();
		const LensLibrary library; // after the screen, which installs the stock one
		const std::string document = lensed.screen.documentJson();
		const std::size_t cards = lensed.panels("cardTitle").size();
		REQUIRE(cards > 0u);
		lensed.window->morph().setEnabled(true);
		const std::uint64_t movers = lensed.window->morph().statistics().movers;
		REQUIRE(lensed.screen.setLens(flowColumns, "lens.list"));
		lensed.settle();
		lensed.finish();
		CHECK(lensed.window->morph().statistics().movers > movers);
		CHECK(lensed.panels("cardTitle").empty());
		rows.push_back(lensed.panels("lensRow").size());
		CHECK(rows.back() >= cards);
		CHECK(lensed.screen.documentJson() == document);
		CHECK(lensed.errors.empty());
		CHECK(lensed.screen.setLens(flowColumns, ""));
		lensed.settle();
		CHECK(lensed.panels("cardTitle").size() == cards);
	}
	REQUIRE(rows.size() == 2u);
	CHECK(rows[0] == rows[1]);
}

TEST_CASE("lenses: the kit's lenses show the collections the screen finds, and fly their items") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		const Folder folder;
		Lensed lensed(flow(notation, folder.path));
		lensed.showRoot();
		const std::string document = lensed.screen.documentJson();
		const std::vector<affresco::format::Collection> found = lensed.screen.collections();
		const auto columns = std::ranges::find(found, std::string(flowColumns), &affresco::format::Collection::address);
		REQUIRE(columns != found.end()); // the address the chooser gives is the layer's
		REQUIRE(columns->panel);
		lensed.window->morph().setEnabled(true);
		for(const char* lens : {"lens.board", "lens.table", "lens.calendar", "lens.gallery"}) {
			CAPTURE(lens);
			const std::uint64_t movers = lensed.window->morph().statistics().movers;
			const bool fits = lensed.screen.setLens(flowColumns, lens);
			if(std::string_view(lens) != "lens.calendar" && std::string_view(lens) != "lens.gallery") REQUIRE(fits);
			if(!fits) continue; // Flow's cards have no date and no image
			lensed.settle();
			lensed.finish();
			CHECK(lensed.errors.empty());
			CHECK(lensed.panels("cardTitle").empty());
			if(std::string_view(lens) == "lens.board") CHECK(lensed.window->morph().statistics().movers > movers);
			// The chooser opens again over the lens: it is told as the collection written, never as its own repeats
			const std::vector<affresco::format::Collection> now = lensed.screen.collections();
			const auto shown = std::ranges::find(now, std::string(flowColumns), &affresco::format::Collection::address);
			REQUIRE(shown != now.end());
			REQUIRE(shown->panel);
			CHECK(shown->items.size() == columns->items.size());
			CHECK(shown->shape.roles == columns->shape.roles);
			CHECK(shown->shape.group.has_value() == columns->shape.group.has_value());
			CHECK(std::ranges::none_of(now, [](const affresco::format::Collection& one) {
				return one.address.starts_with(std::string(flowColumns) + "/");
			}));
			const std::optional<affresco::format::Collection> at = lensed.screen.collectionAt(*shown->panel);
			REQUIRE(at);
			CHECK(at->address == flowColumns);
		}
		CHECK(lensed.screen.setLens(flowColumns, ""));
		lensed.settle();
		CHECK(lensed.screen.documentJson() == document);
		CHECK(lensed.errors.empty());
	}
}

TEST_CASE("lenses: what agents read of a collection gives each name at most 256 bytes, whole characters") {
	std::string name = "a";
	for(int i = 0; i < 300; ++i) name += "\u00e9"; // 'é', two bytes: the 256th byte is a character's first
	json document = listsScreen();
	document["state"]["wide"] = json::array({{{name, "x"}, {"title", "One"}}, {{name, "y"}, {"title", "Two"}}});
	document["root"]["children"][0]["children"][0]["children"].push_back(
	    {{"type", "label"},
		 {"id", "wide"},
		 {"repeat", {{"for", "w"}, {"in", "{{state.wide}}"}}},
		 {"text", "{{w.title}}"}});
	affresco::test::MemoryChannel agent; // outlives the screen
	Lensed lensed(affresco::Screen::fromString(document.dump()));
	lensed.screen.connect(agent, "agent");
	agent.receive(json{{"type", "getDocument"}, {"id", 1}}.dump());
	lensed.window->runDeferredTasks();
	REQUIRE_FALSE(agent.sent.empty());
	bool found = false;
	for(const json& collection : agent.sent.back().at("collections"))
		for(const json& field : collection.at("fields"))
			if(field.at("name").get<std::string>().starts_with("a\u00e9")) {
				found = true;
				CHECK(field.at("name") == name.substr(0, 255));
			}
	CHECK(found);
}

TEST_CASE("lenses: what agents read of a collection seen through a lens names the lens, and only that") {
	const Folder folder;
	affresco::test::MemoryChannel agent; // outlives the screen
	Lensed lensed(flow("json", folder.path));
	lensed.showRoot();
	lensed.screen.connect(agent, "agent");
	int asked = 0;
	const auto collections = [&] {
		agent.receive(json{{"type", "getDocument"}, {"id", ++asked}}.dump());
		lensed.window->runDeferredTasks();
		const auto reply =
		    std::ranges::find_if(agent.sent, [&](const json& one) { return one.value("id", 0) == asked; });
		REQUIRE(reply != agent.sent.end());
		return std::pair{reply->at("document"), reply->at("collections")};
	};
	const auto columns = [](const json& said) {
		const auto found = std::ranges::find_if(said, [](const json& one) { return one.at("address") == std::string(flowColumns); });
		REQUIRE(found != said.end());
		return *found;
	};

	const auto [written, before] = collections();
	CHECK_FALSE(columns(before).contains("lens"));
	CHECK(affresco::intelligence::outline(written, {}, -1, before).find("seen as") == std::string::npos);

	REQUIRE(lensed.screen.setLens(flowColumns, "lens.board"));
	lensed.settle();
	const auto [document, after] = collections();
	CHECK(document == written); // the document as written
	CHECK(columns(after).at("lens") == json{{"name", "lens.board"}, {"mapping", json::object()}});
	CHECK(affresco::intelligence::outline(document, {}, -1, after).contains("\u00b7 seen as Board\n"));

	REQUIRE(lensed.screen.setLens(flowColumns, ""));
	lensed.settle();
	CHECK_FALSE(columns(collections().second).contains("lens"));
	CHECK(lensed.errors.empty());
}

TEST_CASE("lenses attack: a document, a program or a revision can't mark its own node as a lens's root or item") {
	const affresco::format::Rules rules;
	json forged = listsScreen(); // the button, inside a node that claims to be the tasks' lens
	json& button = forged["root"]["children"][0]["children"][4];
	button = {{"type", "column"}, {"lensOf", tasks}, {"children", json::array({button})}};
	CHECK_THROWS_WITH_AS(rules.validate(forged), doctest::Contains("lensOf"), affresco::DocumentError);
	json item = listsScreen();
	item["root"]["children"][0]["children"][0]["children"][0]["lensItem"] = "t1";
	CHECK_THROWS_WITH_AS(rules.validate(item), doctest::Contains("lensItem"), affresco::DocumentError);
	const auto found = affresco::format::check(forged, forged["state"], {});
	REQUIRE(found);
	CHECK(std::ranges::any_of(*found, [](const auto& finding) { return finding.problem.contains("lensOf"); }));

	affresco::Screen screen = affresco::Screen::fromString(listsScreen().dump());
	std::string error;
	CHECK_FALSE(screen.applyRevision(
	    json{{"author", "agent"}, {"add", {{"/root/children/0/children/4/lensOf", std::string(tasks)}}}}.dump(),
	    &error));
	CHECK(error.find("lensOf") != std::string::npos);
	CHECK_FALSE(
	    screen.applyRevision(json{{"author", "agent"}, {"add", {{"#task/lensItem", "{{task.id}}"}}}}.dump(), &error));
	CHECK(error.find("lensItem") != std::string::npos);
	CHECK(screen.applyRevision(json{{"author", "agent"}, {"set", {{"#task/text", "lensOfficer"}}}}.dump(), &error));
}

TEST_CASE("lenses attack: a program can't spell the layer's names past the check, with escapes or by joining texts") {
	const affresco::format::Rules rules;
	const auto built = [](std::string_view body) {
		const std::string program =
		    "(ns lensed.index)\n\n(defscreen main \"A column.\"\n  (column#cards\n    " + std::string(body) + "))\n";
		return affresco::lisp::buildDocument(affresco::lisp::readDocument(program, "index.screen.lisp"));
	};
	CHECK_THROWS_WITH_AS(rules.validate(built(R"((label :text "{{length(lens\u0049tems('/root'))}}"))")),
	                     doctest::Contains("lensItems"), affresco::DocumentError);
	CHECK_THROWS_WITH_AS(rules.validate(built(R"((label :text ~(str "{{length(lens" "Items('/root'))}}")))")),
	                     doctest::Contains("lensItems"), affresco::DocumentError);
	CHECK_THROWS_WITH_AS(rules.validate(built(R"((label :text "Go" :onClick ~(str "lens" "Set")))")),
	                     doctest::Contains("lensSet"), affresco::DocumentError);
	CHECK_THROWS_WITH_AS(rules.validate(built(R"((label :text ~(str "lens" "Of")))")), doctest::Contains("lensOf"),
	                     affresco::DocumentError);
	CHECK_NOTHROW(rules.validate(built(R"((label :text ~(str "lens" "es")))")));
}

TEST_CASE("lenses attack: the layer answers only its own calls, from its own root's \"with\"") {
	using affresco::format::isLensCallAt;
	const std::string root = affresco::format::lensBuiltPath(tasks);
	CHECK(isLensCallAt(root + ".with.items.$lensItems", tasks, ""));
	CHECK(isLensCallAt(root + ".with.group.$lensItems", tasks, "group"));
	CHECK_FALSE(isLensCallAt(root + ".with.group.$lensItems", tasks, ""));
	CHECK_FALSE(isLensCallAt(root + ".text.$lensItems", tasks, ""));                   // another key of the root
	CHECK_FALSE(isLensCallAt(root + ".children[0].with.items.$lensItems", tasks, "")); // a node inside it
	CHECK_FALSE(isLensCallAt("root.children[0].children[4].with.items.$lensItems", tasks, "")); // a node elsewhere
	CHECK_FALSE(isLensCallAt("actions.go[0].with.items.$lensItems", tasks, ""));
}

TEST_CASE("lenses attack: a computed run of the lens's own action, outside a lens, changes nothing") {
	json document = listsScreen();
	document["root"]["children"][0]["children"][4]["onClick"] = json::array(
	    {{{"run", "{{'lens' + 'Set'}}"}, {"with", {{"item", "t1"}, {"field", "title"}, {"value", "Forged"}}}}});
	Lensed lensed(affresco::Screen::fromString(document.dump()));
	REQUIRE(lensed.errors.empty()); // no name of the layer's is written
	REQUIRE(lensed.screen.setLens(tasks, "lens.list"));
	lensed.settle();
	lensed.click(lensed.panels("pointButton").front());
	CHECK(taskField(lensed.screen.data(), "t1", "title") == "One");
	REQUIRE(lensed.errors.size() == 1u);
	CHECK(lensed.errors.front().find("inside a lens only") != std::string::npos);
}

TEST_CASE("lenses: a collection inside another's rows is no lens's: a lens would write for one row's only") {
	const std::string cards = std::string(lanes) + "/children/0"; // one list of cards in each lane
	const json document = listsScreen();
	CHECK(affresco::format::lensTarget(document, lanes));
	CHECK_FALSE(affresco::format::lensTarget(document, cards));
	Lensed lensed(affresco::Screen::fromString(document.dump()));
	CHECK_FALSE(lensed.screen.setLens(cards, "lens.list"));
	CHECK(lensed.screen.lenses().empty());
	const std::vector<Panel*> shown = lensed.panels("card");
	REQUIRE(shown.size() == 3u);
	REQUIRE(shown.front()->isShown()); // the last card is cut off below its lane: only what is seen offers a lens
	const std::optional<affresco::format::Collection> offered = lensed.screen.collectionAt(*shown.front());
	REQUIRE(offered);
	CHECK(offered->address == lanes); // a card offers its lanes' lens, never its own
	CHECK_FALSE(lensed.screen.collectionAt(*shown.back()));
	CHECK(lensed.errors.empty());
}

TEST_CASE("lenses attack: an address that would end the lens's quoted text is never written into it") {
	CHECK(affresco::format::lensUse("/root/children/0", "lens.list", json::object(), false)["with"]["items"] ==
	      "{{lensItems('/root/children/0')}}");
	for(const std::string_view address :
	    {"/root/children/0')+lensItems('/x", "/root/children/0'}}{{1", "/state/x", "/root/children/0\\'", "root"})
		CHECK(affresco::format::lensUse(address, "lens.list", json::object(), false).is_null());
}

TEST_CASE("lenses: a date written over a moment keeps its time of day, and none from one too far to be a moment") {
	using affresco::format::timeOfDay;
	CHECK(timeOfDay(json(1796126400000)) == 43200000); // noon
	CHECK(timeOfDay(json(-1)) == 86399999);            // the last moment of 31 December 1969
	CHECK(timeOfDay(json(43200000.5)) == 43200000);
	CHECK(timeOfDay(json(1e300)) == 0); // no whole number holds it: never cast
	CHECK(timeOfDay(json(-1e300)) == 0);
	CHECK(timeOfDay(json(18446744073709551615U)) == static_cast<std::int64_t>(18446744073709551615U % 86400000U));
	CHECK(timeOfDay(json("noon")) == 0);
	CHECK(timeOfDay(json()) == 0);
}

namespace {

/// listsScreen() with one more collection, after the others: a column of labels over the state's `extra`, whose rows
/// may have a "let".
/// @param items The state's `extra`.
/// @param let The rows' "let", or null for none.
/// @return The document; the collection is at extraItems.
json withExtra(const json& items, const json& let) {
	json document = listsScreen();
	json label = {{"type", "label"},       {"id", "extra"}, {"repeat", {{"for", "x"}, {"in", "state.extra"}}},
	              {"text", "{{x.title}}"}, {"height", 20},  {"width", 200}};
	if(!let.is_null()) label["let"] = let;
	document["state"]["extra"] = items;
	document["root"]["children"][0]["children"].push_back(
	    {{"type", "column"}, {"height", 60}, {"alignSelf", "stretch"}, {"children", json::array({label})}});
	return document;
}

constexpr std::string_view extraItems = "/root/children/0/children/5/children/0"; ///< withExtra()'s collection.

} // namespace

TEST_CASE("lenses: the fields told of wide items stop at 64, the first in order; the items keep them all") {
	json items = json::array();
	for(int i = 0; i < 3; ++i) {
		json item = {{"id", "w" + std::to_string(i)}, {"title", "t" + std::to_string(i)}};
		for(int f = 0; f < 1000; ++f) item[std::format("f{:03}", f)] = f;
		items.push_back(std::move(item));
	}
	Lensed lensed(affresco::Screen::fromString(withExtra(items, nullptr).dump()));
	CHECK(lensed.screen.setLens(extraItems, "lens.list", {{"title", "f010"}}));
	CHECK_FALSE(lensed.screen.setLens(extraItems, "lens.list", {{"title", "f500"}})); // past the 64 told
	lensed.settle();
	REQUIRE(lensed.panels("lensRow").size() == 3u);
	lensed.change(2, "f010", 7);
	CHECK(lensed.state()["extra"][2]["f010"] == 7);
	CHECK(lensed.state()["extra"][2]["f999"] == 999); // the item keeps the fields past them
	CHECK(lensed.errors.empty());
}

TEST_CASE("lenses: only the item itself identifies it, never an object its row's let holds; whole-number ids count") {
	// Every item's row holds its owner, a record-like object: the items have no identity of their own
	Lensed owned(affresco::Screen::fromString(
	    withExtra(json::parse(R"([{"title": "a"}, {"title": "b"}])"), {{"owner", "{{ {id: 'p1', name: 'Ann'} }}"}})
	        .dump()));
	REQUIRE(owned.screen.setLens(extraItems, "lens.list"));
	owned.settle();
	REQUIRE(owned.panels("lensRow").size() == 2u);
	owned.change(0, "title", "Changed");
	CHECK(owned.state()["extra"] == json::parse(R"([{"title": "a"}, {"title": "b"}])")); // neither is written
	CHECK(owned.errors.size() == 1u);

	Lensed numbered(affresco::Screen::fromString(
	    withExtra(json::parse(R"([{"id": 1, "title": "a"}, {"id": 2, "title": "b"}])"), nullptr).dump()));
	REQUIRE(numbered.screen.setLens(extraItems, "lens.list"));
	numbered.settle();
	numbered.change(1, "title", "Changed");
	CHECK(numbered.state()["extra"][1]["title"] == "Changed");
	CHECK(numbered.state()["extra"][0]["title"] == "a");
	CHECK(numbered.errors.empty());
}

// NOLINTEND(bugprone-unchecked-optional-access)
