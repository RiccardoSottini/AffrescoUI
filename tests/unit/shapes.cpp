/// @file
/// What the runtime infers each collection holds (Runtime::collections()): where its items come from (repeats,
/// `list`, `table` and `tree` nodes), the types of their fields from each source of evidence, the roles, the ties
/// between fields, groups in a document and in a program, data records, the node's `shape`, the app's commands
/// left out, and the sample of 200 items; and that none of it runs while the screen updates.

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/format/Shapes.hpp>
#include <affresco/lisp/Document.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::format::Collection;
using affresco::format::Shape;
using affresco::format::ShapeFieldType;
using affresco::format::ShapeKind;

namespace {

/// A document built on a headless window.
struct Built {
	ManualClock clock;                                                                ///< The window's time.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 600, clock); ///< Outlives the runtime.
	affresco::format::Rules rules;                                                    ///< The format's rules.
	affresco::vcs::Repository repository;                                             ///< The document.
	affresco::format::Runtime runtime;                                                ///< The panels.

	/// Builds a document and draws its first frame.
	/// @param document It.
	explicit Built(const json& document) : repository(rules, document), runtime(repository, ".") {
		runtime.build(*window);
		window->render();
	}

	/// The one collection the runtime finds.
	/// @return It.
	[[nodiscard]] Collection only() const {
		std::vector<Collection> found = runtime.collections();
		REQUIRE(found.size() == 1u);
		return found.empty() ? Collection() : std::move(found.front());
	}
};

/// A screen that repeats a label over some items.
/// @param items The items, in the state as `items`.
/// @param extra More keys of the document (`stateTypes`, `models`...), merged in.
/// @param repeat More keys of the repeat (`key`...), merged in.
/// @param in What the repeat goes over.
/// @return The document.
json listScreen(const json& items, const json& extra = json::object(), const json& repeat = json::object(),
                const std::string& in = "state.items") {
	json document = {
	    {"format", "affrescoui-screen"},
	    {"version", 2},
	    {"state", {{"items", items}}},
	    {"root",
		 {{"id", "root"},
		  {"children",
		   {{{"id", "list"},
		     {"type", "column"},
		     {"children", {{{"repeat", {{"for", "item"}, {"in", in}}}, {"type", "label"}, {"text", "row"}}}}}}}}}};
	document["root"]["children"][0]["children"][0]["repeat"].update(repeat);
	document.update(extra);
	return document;
}

/// Where listScreen()'s repeat is written.
constexpr std::string_view listAddress = "/root/children/0/children/0";

/// A field of a shape.
/// @param shape The shape.
/// @param name The field's name.
/// @return It, or an empty field (with no name) if the shape has none.
affresco::format::ShapeField field(const Shape& shape, std::string_view name) {
	const auto found = std::ranges::find(shape.fields, name, &affresco::format::ShapeField::name);
	return found != shape.fields.end() ? *found : affresco::format::ShapeField{};
}

/// The field playing a role.
/// @param shape The shape.
/// @param role The role.
/// @return Its name, or empty if no field plays it.
std::string role(const Shape& shape, std::string_view role) {
	const auto found = shape.roles.find(role);
	return found != shape.roles.end() ? found->second : std::string();
}

/// Some items whose fields say every role but `reference` by type and name.
/// @return They.
json everyRole() {
	return json::parse(R"([
		{ "title": "Paint the hall", "notes": "Two coats", "due": "2026-03-01", "start": "2026-02-20",
		  "end": "2026-03-04", "status": "open", "priority": "high", "owner": "Ana", "city": "Lyon",
		  "cover": "hall.png", "price": 120.5, "progress": 0.5, "tags": ["home"] },
		{ "title": "Fix the door", "notes": "The hinge", "due": "2026-03-02", "start": "2026-02-21",
		  "end": "2026-03-05", "status": "open", "priority": "low", "owner": "Ben", "city": "Lyon",
		  "cover": "door.png", "price": 40.25, "progress": 0.25, "tags": [] },
		{ "title": "Clean the yard", "notes": "", "due": "2026-03-03", "start": "2026-02-22",
		  "end": "2026-03-06", "status": "done", "priority": "high", "owner": "Ana", "city": "Nice",
		  "cover": "yard.png", "price": 15.75, "progress": 1.5, "tags": ["out"] },
		{ "title": "Wash the car", "notes": "Inside too", "due": "2026-03-04", "start": "2026-02-23",
		  "end": "2026-03-07", "status": "done", "priority": "low", "owner": "Ben", "city": "Nice",
		  "cover": "car.png", "price": 9.5, "progress": 0.75, "tags": ["out", "car"] }
	])");
}

/// A board: columns, each with the cards whose `column` is the column's number.
/// @return The document.
json boardScreen() {
	return json::parse(R"json({
		"format": "affrescoui-screen", "version": 2,
		"state": {
			"columns": [ { "name": "To do" }, { "name": "Doing" }, { "name": "Done" } ],
			"cards": [ { "id": "a", "column": 0, "title": "One" }, { "id": "b", "column": 1, "title": "Two" },
			           { "id": "c", "column": 1, "title": "Three" }, { "id": "d", "column": 2, "title": "Four" } ]
		},
		"root": { "id": "board", "type": "row", "children": [
			{ "repeat": { "for": "column", "in": "state.columns", "index": "c" }, "type": "column", "children": [
				{ "type": "label", "text": "{{column.name}}" },
				{ "repeat": { "for": "card", "in": "filter(state.cards, it.column == c)", "key": "id" },
				  "type": "label", "text": "{{card.title}}" }
			] }
		] }
	})json");
}

/// A program's board: the same as boardScreen(), written in Lisp.
constexpr std::string_view boardProgram = R"((ns board.index)

(defstate columns [{:name "To do"} {:name "Doing"} {:name "Done"}])
(defstate cards [{:id "a" :column 0 :title "One"} {:id "b" :column 1 :title "Two"}
                 {:id "c" :column 1 :title "Three"} {:id "d" :column 2 :title "Four"}])

(defview column-of "A column and its cards." [column c]
  `(column
     (label :text ~column.name)
     ~(repeat [card (filter #(= (:column %) c) state.cards) :key card.id]
        `(label :text ~card.title))))

(defscreen main "A board."
  (row#board
    ~(repeat [column state.columns :index c]
       (column-of column c))))
)";

/// A screen of tasks from a data model, repeated as `in`, beside notes.
/// @param in What the repeat goes over.
/// @param shared Whether a note has the id of a task, with the same title.
/// @return The document.
json tasksScreen(const std::string& in = "data.tasks", bool shared = false) {
	json document = listScreen(nullptr, json::parse(R"({ "models": { "tasks": { "version": 1, "fields": {
		"title": { "type": "string", "required": true },
		"due": { "type": "date" },
		"size": { "type": "integer" },
		"kind": { "type": "enum", "values": ["bug", "chore"] } },
		"seed": [ { "id": "t1", "title": "One", "due": "2026-01-02", "size": 1, "kind": "bug" },
		          { "id": "t2", "title": "Two", "due": "2026-01-03", "size": 2, "kind": "chore" } ] },
		"notes": { "version": 1, "fields": { "title": { "type": "string" } },
		"seed": [ { "id": "n1", "title": "One" } ] } } })"),
	                           {{"key", "id"}}, in);
	if(shared) document["models"]["notes"]["seed"][0]["id"] = "t1";
	return document;
}

} // namespace

TEST_CASE("shapes: the fields' types, from the model, then stateTypes, then the values") {
	SUBCASE("the values") {
		const Built built(listScreen(json::parse(R"([
			{ "name": "a", "on": "2026-01-02", "at": "2026-01-02T10:00:00Z", "pic": "a.svg", "ok": true,
			  "n": 3, "x": 1.5, "list": [1], "more": { "k": 1 }, "kind": "red" },
			{ "name": "b", "on": "2026-01-03", "at": "2026-01-03T10:00:00Z", "pic": "b.png", "ok": false,
			  "n": 4, "x": 2, "list": [], "more": {}, "kind": "red" },
			{ "name": "c", "on": "2026-01-04", "at": "2026-01-04T10:00:00Z", "pic": "c.jpg", "ok": true,
			  "n": 5, "x": 3, "list": [], "more": {}, "kind": "blue" },
			{ "name": "d", "on": "2026-01-05", "at": "2026-01-05T10:00:00Z", "pic": "d.webp", "ok": true,
			  "n": 6, "x": 4, "list": [], "more": {}, "kind": "blue" }
		])")));
		const Collection collection = built.only();
		const Shape& shape = collection.shape;
		CHECK(collection.address == listAddress);
		CHECK(shape.address == listAddress);
		CHECK(shape.kind == ShapeKind::Records);
		CHECK(shape.count == 4u);
		CHECK(collection.items.size() == 4u);
		CHECK(field(shape, "name").type == ShapeFieldType::Text);
		CHECK(field(shape, "on").type == ShapeFieldType::Date);
		CHECK(field(shape, "at").type == ShapeFieldType::DateTime);
		CHECK(field(shape, "pic").type == ShapeFieldType::Image);
		CHECK(field(shape, "ok").type == ShapeFieldType::Boolean);
		CHECK(field(shape, "n").type == ShapeFieldType::Integer);
		CHECK(field(shape, "x").type == ShapeFieldType::Number);
		CHECK(field(shape, "list").type == ShapeFieldType::List);
		CHECK(field(shape, "more").type == ShapeFieldType::Object);
		CHECK(field(shape, "kind").type == ShapeFieldType::Enum);
		CHECK(field(shape, "kind").values == std::vector<json>{"red", "blue"});
	}
	SUBCASE("stateTypes over the values") {
		const json items = json::parse(R"([ { "score": 1, "label": "a" }, { "score": 2, "label": "b" } ])");
		CHECK(field(Built(listScreen(items)).only().shape, "score").type == ShapeFieldType::Integer);
		const Built typed(listScreen(items, json::parse(R"({ "stateTypes": { "items": { "type": "array",
			"items": { "type": "object", "properties": { "score": { "type": "number" },
			                                            "label": { "enum": ["a", "b", "c"] } } } } } })")));
		const Shape shape = typed.only().shape;
		CHECK(field(shape, "score").type == ShapeFieldType::Number);
		CHECK(field(shape, "label").type == ShapeFieldType::Enum);
		CHECK(field(shape, "label").values == std::vector<json>{"a", "b", "c"});
	}
	SUBCASE("the model over both") {
		const Built built(tasksScreen());
		const Shape shape = built.only().shape;
		CHECK(shape.record == "tasks");
		CHECK(shape.identity == "id");
		CHECK(field(shape, "due").type == ShapeFieldType::Date);
		CHECK(field(shape, "size").type == ShapeFieldType::Integer);
		CHECK(field(shape, "kind").type == ShapeFieldType::Enum);
		CHECK(field(shape, "kind").values == std::vector<json>{"bug", "chore"});
		CHECK(field(shape, "title").type == ShapeFieldType::Text);
	}
}

TEST_CASE("shapes: each role, by type first and name second") {
	const Shape shape = Built(listScreen(everyRole())).only().shape;
	CHECK(role(shape, "title") == "title");
	CHECK(role(shape, "description") == "notes");
	CHECK(role(shape, "date") == "due");
	CHECK(role(shape, "start") == "start");
	CHECK(role(shape, "end") == "end");
	CHECK(role(shape, "status") == "status");
	CHECK(role(shape, "priority") == "priority");
	CHECK(role(shape, "person") == "owner");
	CHECK(role(shape, "place") == "city");
	CHECK(role(shape, "image") == "cover");
	CHECK(role(shape, "amount") == "price");
	CHECK(role(shape, "progress") == "progress");
	CHECK(role(shape, "tags") == "tags");
	CHECK(field(shape, "cover").role == "image");

	// A reference: the model's type alone
	const Built referenced(listScreen(nullptr, json::parse(R"({ "models": {
		"people": { "version": 1, "fields": { "name": { "type": "string" } }, "seed": [ { "id": "p1", "name": "Ana" } ] },
		"jobs": { "version": 1, "fields": { "label": { "type": "string" },
		                                    "by": { "type": "reference", "to": "people" } },
		          "seed": [ { "id": "j1", "label": "One", "by": "p1" }, { "id": "j2", "label": "Two", "by": "p1" } ] } } })"),
	                                  json::object(), "data.jobs"));
	CHECK(role(referenced.only().shape, "reference") == "by");
}

TEST_CASE("shapes: types beat names, and ties go to the declared type, the stronger name, then the first field") {
	// An integer is never a date, a text that isn't an image never an image
	const Shape wrong = Built(listScreen(json::parse(R"([ { "label": "a", "due": 3, "icon": "star" },
		{ "label": "b", "due": 4, "icon": "moon" } ])")))
	                        .only()
	                        .shape;
	CHECK(role(wrong, "date").empty());
	CHECK(role(wrong, "image").empty());
	CHECK(field(wrong, "icon").type == ShapeFieldType::Text);
	CHECK(role(wrong, "title") == "label");

	// The stronger name: "name" over "subtitle", whatever the order
	const Shape stronger = Built(listScreen(json::parse(R"([ { "subtitle": "x", "name": "a" },
		{ "subtitle": "y", "name": "b" } ])")))
	                           .only()
	                           .shape;
	CHECK(role(stronger, "title") == "name");

	// The same strength: the first field
	const Shape first =
	    Built(listScreen(json::parse(R"([ { "name": "a", "title": "x" }, { "name": "b", "title": "y" } ])")))
	        .only()
	        .shape;
	CHECK(role(first, "title") == "name");

	// The declared type: a model's date over a stronger name whose values only look like dates
	const Shape declared = Built(listScreen(nullptr, json::parse(R"({ "models": { "events": { "version": 1, "fields": {
		"label": { "type": "string" }, "when": { "type": "date" }, "date": { "type": "string" } },
		"seed": [ { "id": "e1", "label": "One", "when": "2026-01-02", "date": "2026-01-05" },
		          { "id": "e2", "label": "Two", "when": "2026-01-03", "date": "2026-01-06" } ] } } })"),
	                                        json::object(), "data.events"))
	                           .only()
	                           .shape;
	CHECK(field(declared, "date").type == ShapeFieldType::Date); // refined by its values
	CHECK(role(declared, "date") == "when");
}

TEST_CASE("shapes: a group, in a document and in a program") {
	const auto check = [](const Collection& board) {
		CHECK(board.shape.count == 4u);
		REQUIRE(board.shape.group);
		const affresco::format::ShapeGroup group = board.shape.group.value_or(affresco::format::ShapeGroup{});
		CHECK(group.field == "column");
		CHECK(group.labels == std::vector<std::string>{"To do", "Doing", "Done"});
		CHECK(role(board.shape, "title") == "title");
		CHECK(board.shape.identity == "id");
	};
	SUBCASE("a document") {
		Built built(boardScreen());
		const std::vector<Collection> found = built.runtime.collections();
		REQUIRE(found.size() == 1u); // the columns are the group, no collection of their own
		CHECK(found.front().address == "/root/children/0");
		check(found.front());

		// Any panel of a card or a column is in it
		const affresco::Panel* board = built.runtime.find("board");
		REQUIRE(board);
		REQUIRE(board->children().size() == 3u);
		const affresco::Panel& doing = *board->children()[1];
		REQUIRE(doing.children().size() == 3u);
		const std::optional<Collection> at = built.runtime.collectionAt(*doing.children()[2]);
		REQUIRE(at);
		CHECK(at.value_or(Collection()).address == "/root/children/0");
		CHECK(built.runtime.collectionAt(doing));
		CHECK(built.runtime.collectionAt(*board)); // the panel the collection is built in
		CHECK(built.runtime.shapeOf("/root/children/0"));
		CHECK_FALSE(built.runtime.shapeOf("/root/children/0/children/1"));
	}
	SUBCASE("a program") {
		const json document =
		    affresco::lisp::buildDocument(affresco::lisp::readDocument(boardProgram, "index.screen.lisp"));
		const Built built(document);
		check(built.only());
	}
	SUBCASE("rows not built: the inner list evaluated in the outer row") {
		json document = boardScreen();
		document["root"]["children"][0]["when"] = "{{c != 1}}"; // the second column isn't built
		const Built built(document);
		check(built.only());
	}
	SUBCASE("no field names the rows: two collections") {
		json document = boardScreen();
		document["root"]["children"][0]["children"][1]["repeat"]["in"] = "state.cards";
		const Built built(document);
		const std::vector<Collection> found = built.runtime.collections();
		REQUIRE(found.size() == 2u);
		CHECK_FALSE(found[0].shape.group);
		CHECK(found[0].shape.count == 3u);  // the columns
		CHECK(found[1].shape.count == 12u); // each card in each column
	}
}

TEST_CASE("shapes: records, resolved, ambiguous, differing or none") {
	SUBCASE("resolved: the item gets the record's fields") {
		const Built built(tasksScreen("map(data.tasks, {id: it.id, title: it.title})"));
		const Collection collection = built.only();
		CHECK(collection.shape.record == "tasks");
		REQUIRE(collection.items.size() == 2u);
		CHECK(collection.items[0]["due"] == "2026-01-02"); // merge(record, item)
		CHECK(field(collection.shape, "due").type == ShapeFieldType::Date);
	}
	SUBCASE("by `ref`") {
		const Built built(tasksScreen("map(data.tasks, {ref: it.id, title: it.title})"));
		const Collection collection = built.only();
		CHECK(collection.shape.identity == "ref");
		CHECK(collection.shape.record == "tasks");
	}
	SUBCASE("ambiguous: two collections hold the id") {
		const Built built(tasksScreen("map(data.tasks, {id: it.id, title: it.title})", true));
		CHECK(built.only().shape.record.empty());
	}
	SUBCASE("a differing field") {
		const Built built(tasksScreen("map(data.tasks, {id: it.id, title: it.title, size: 9})"));
		CHECK(built.only().shape.record.empty());
	}
	SUBCASE("none") {
		const Built built(tasksScreen("map(data.tasks, {id: it.id + 'x', title: it.title})"));
		const Collection collection = built.only();
		CHECK(collection.shape.record.empty());
		CHECK_FALSE(collection.items[0].contains("due"));
	}
}

TEST_CASE("shapes: the node's shape wins role by role, an expression per item, and false hides it") {
	SUBCASE("roles") {
		const Built built(listScreen(everyRole(), json::object(), json::object()));
		json document = listScreen(everyRole());
		document["root"]["children"][0]["shape"] = {{"title", "notes"}, {"image", "{{'covers/' + it.cover}}"}};
		const Built shaped(document);
		const Collection collection = shaped.only();
		const Shape& shape = collection.shape;
		CHECK(role(shape, "title") == "notes");
		CHECK(field(shape, "notes").role == "title");
		CHECK(role(shape, "description").empty()); // "notes" played it
		CHECK(field(shape, "title").role.empty());
		CHECK(role(shape, "date") == "due"); // the others as inferred
		CHECK(role(shape, "image") == "{{'covers/' + it.cover}}");
		CHECK(field(shape, "cover").role.empty());
		CHECK(collection.items[0]["{{'covers/' + it.cover}}"] == "covers/hall.png");
		CHECK(role(built.only().shape, "title") == "title");
	}
	SUBCASE("on the repeated node") {
		json document = listScreen(everyRole());
		document["root"]["children"][0]["children"][0]["shape"] = {{"person", "city"}};
		CHECK(role(Built(document).only().shape, "person") == "city");
	}
	SUBCASE("false") {
		json document = listScreen(everyRole());
		document["root"]["children"][0]["shape"] = false;
		const Built built(document);
		CHECK(built.runtime.collections().empty());
		CHECK_FALSE(built.runtime.shapeOf(listAddress));
	}
}

TEST_CASE("shapes: the app's commands are no collection: menus, bars, palettes and keys") {
	const json actions = json::parse(R"({ "add": [], "open": [],
		"save": { "title": "Save", "category": "File", "do": "add" } })");
	const auto none = [](const json& document) { return Built(document).runtime.collections().empty(); };
	SUBCASE("a menu's or a bar's items, written") {
		CHECK(none(listScreen(json::parse(R"([ { "title": "New", "run": "add", "key": "mod+n" }, { "separator": true },
			{ "title": "Open", "run": "open", "with": { "recent": true }, "checked": false },
			{ "title": "Scenes", "enabled": false, "keyLabel": "Not yet" } ])"))));
		CHECK(none(listScreen(
		    json::parse(R"([ { "title": "Recent", "submenu": [] }, { "title": "Quit", "run": "app.quit" } ])"))));
	}
	SUBCASE("a dialog's buttons") {
		CHECK(none(listScreen(json::parse(
		    R"([ { "title": "Close", "run": null }, { "title": "Save", "run": "save", "default": true } ])"))));
	}
	SUBCASE("the menus, commands and keybindings variables") {
		const json menus = {
		    {"actions", actions},
		    {"menus", {{"file", {{"new", {{"run", "add"}}}, {"save", {{"run", "save"}, {"group", "2"}}}}}}},
		    {"keys", {{"mod+s", "save"}, {"mod+o", "open"}}}};
		CHECK(none(listScreen(json::array(), menus, json::object(), "menus.file")));
		CHECK(none(listScreen(json::array(), menus, json::object(), "commands")));
		CHECK(none(listScreen(json::array(), menus, json::object(), "keybindings")));
	}
	SUBCASE("a palette's matches") {
		CHECK(none(listScreen(json::parse(R"([ { "item": { "title": "Save", "run": "save" }, "score": 3, "index": 0 },
			{ "item": { "name": "save", "title": "Save", "category": "File", "enabled": true }, "score": 1, "index": 1 } ])"))));
	}
	SUBCASE("a menu bar's menus, and the lists in their rows") {
		const Built built(json::parse(R"({
			"format": "affrescoui-screen", "version": 2,
			"state": { "bar": [ { "name": "file", "title": "File", "items": [ { "title": "New", "run": "add" } ] },
			                    { "name": "edit", "title": "Edit", "items": [ { "title": "Undo", "run": "undo" } ] } ] },
			"root": { "type": "row", "children": [
				{ "repeat": { "for": "m", "in": "state.bar" }, "type": "column", "children": [
					{ "repeat": { "for": "i", "in": "{{m.items}}" }, "type": "label", "text": "{{i.title}}" } ] } ] }
		})"));
		CHECK(built.runtime.collections().empty());
	}
	SUBCASE("data that looks like them is still data") {
		CHECK(Built(listScreen(
		                json::parse(R"([ { "title": "Build", "run": "#42" }, { "title": "Test", "run": "#43" } ])")))
		          .only()
		          .shape.count == 2u);
		CHECK(Built(listScreen(json::parse(
		                R"([ { "title": "New", "run": "add" }, { "title": "Note", "due": "2026-12-18" } ])")))
		          .only()
		          .shape.count == 2u);
		CHECK(
		    Built(listScreen(json::parse(R"([ { "separator": true }, { "separator": true } ])"))).only().shape.count ==
		    2u);
		CHECK(Built(listScreen(json::parse(R"([ { "title": "Draft", "enabled": false }, { "title": "Sent" } ])")))
		          .only()
		          .shape.count == 2u);
	}
	SUBCASE("a shape object makes them a collection") {
		json document =
		    listScreen(json::parse(R"([ { "title": "New", "run": "add" }, { "title": "Open", "run": "open" } ])"));
		document["root"]["children"][0]["shape"] = {{"title", "title"}};
		CHECK(role(Built(document).only().shape, "title") == "title");
	}
}

TEST_CASE("shapes: the node's shape is evaluated within a work budget") {
	json document = listScreen(everyRole());
	document["root"]["children"][0]["shape"] = {
	    {"image", "{{count(map(range(10000), count(map(range(10000), it))))}}"}}; // 10^8 operations an item
	const Built built(document);
	const auto started = std::chrono::steady_clock::now();
	const Collection collection = built.only();
	CHECK(std::chrono::steady_clock::now() - started < std::chrono::seconds(10));
	for(const json& item : collection.items) CHECK(item[role(collection.shape, "image")].is_null());
	CHECK(role(collection.shape, "title") == "title"); // the rest as inferred
}

TEST_CASE("shapes: once the work budget is spent, the shape's other roles and items read as null, unevaluated") {
	json items = json::array();
	for(int i = 0; i < 3000; ++i) items.push_back({{"title", "t" + std::to_string(i)}, {"n", i}});
	json document = listScreen(items);
	document["root"]["children"][0]["shape"] = {
	    {"image", "{{count(map(range(10000), count(map(range(10000), it))))}}"}, // 10^8 operations: all of it
	    {"amount", "{{it.n + 1}}"},
	    {"description", "{{it.title}}"}};
	const Built built(document);
	const auto started = std::chrono::steady_clock::now();
	const Collection collection = built.only();
	CHECK(std::chrono::steady_clock::now() - started < std::chrono::seconds(10));
	REQUIRE(collection.items.size() == 3000u);
	for(const char* name : {"image", "amount", "description"}) {
		const std::string field = role(collection.shape, name);
		CHECK_FALSE(field.empty());
		CHECK(std::ranges::all_of(collection.items,
		                          [&](const json& item) { return item.contains(field) && item.at(field).is_null(); }));
	}
}

TEST_CASE("shapes: items with many fields are typed by their first ones") {
	json wide = json::object();
	for(int i = 0; i < 40000; ++i) wide["f" + std::to_string(i)] = i;
	const json items = json::array({wide, wide});
	const auto started = std::chrono::steady_clock::now();
	const Collection collection = Built(listScreen(items)).only();
	CHECK(std::chrono::steady_clock::now() - started < std::chrono::seconds(5));
	CHECK(collection.shape.fields.size() == 256u); // mostFields
	CHECK(collection.shape.fields.front().name == "f0");
}

TEST_CASE("shapes: series, trees, lists and tables") {
	SUBCASE("plain numbers") {
		const Shape shape = Built(listScreen({3, 1.5, 4, 1})).only().shape;
		CHECK(shape.kind == ShapeKind::Series);
		CHECK(shape.roles.empty());
	}
	SUBCASE("a date and a number") {
		const Shape shape = Built(listScreen(json::parse(R"([ { "date": "2026-01-01", "value": 3.5 },
			{ "date": "2026-01-02", "value": 4 } ])")))
		                        .only()
		                        .shape;
		CHECK(shape.kind == ShapeKind::Series);
	}
	SUBCASE("an index and a number") {
		CHECK(Built(listScreen(json::parse(R"([ { "index": 0, "value": 3.5 }, { "index": 1, "value": 4 } ])")))
		          .only()
		          .shape.kind == ShapeKind::Series);
	}
	SUBCASE("the fields the data store writes don't count") {
		CHECK(Built(listScreen(json::parse(R"([ { "id": "a", "created": 1, "updated": 2, "day": "Mon", "kwh": 3.5 },
			{ "id": "b", "created": 1, "updated": 2, "day": "Tue", "kwh": 4 } ])")))
		          .only()
		          .shape.kind == ShapeKind::Series);
		CHECK(Built(listScreen(json::parse(R"([ { "id": "a", "kwh": 3.5 }, { "id": "b", "kwh": 4 } ])")))
		          .only()
		          .shape.kind == ShapeKind::Records);
	}
	SUBCASE("two numbers are no series") {
		CHECK(Built(listScreen(json::parse(R"([ { "a": 1, "b": 2 }, { "a": 3, "b": 4 } ])"))).only().shape.kind ==
		      ShapeKind::Records);
	}
	SUBCASE("children: a tree") {
		CHECK(Built(listScreen(json::parse(R"([ { "name": "a", "children": [ { "name": "b" } ] },
			{ "name": "c", "children": [] } ])")))
		          .only()
		          .shape.kind == ShapeKind::Tree);
	}
	SUBCASE("a list, a table and a tree node's items") {
		const Built built(json::parse(R"({
			"format": "affrescoui-screen", "version": 2,
			"state": { "people": [ { "id": "a", "name": "Ana", "city": "Lyon" }, { "id": "b", "name": "Ben", "city": "Nice" } ] },
			"root": { "type": "column", "children": [
				{ "type": "list", "items": "{{state.people}}", "height": 80 },
				{ "type": "table", "items": "{{state.people}}", "columns": [ { "id": "name", "title": "Name" } ],
				  "height": 80 },
				{ "type": "tree", "items": "{{[{id: 'a', label: 'a', children: []}]}}", "height": 80 }
			] }
		})"));
		const std::vector<Collection> found = built.runtime.collections();
		REQUIRE(found.size() == 3u);
		CHECK(found[0].address == "/root/children/0");
		CHECK(role(found[0].shape, "title") == "name");
		CHECK(role(found[0].shape, "place") == "city");
		CHECK(found[1].address == "/root/children/1");
		CHECK(found[1].shape.count == 2u);
		CHECK(found[2].shape.kind == ShapeKind::Tree);
	}
	SUBCASE("items that aren't objects are no collection") {
		CHECK(Built(listScreen({"a", "b"})).runtime.collections().empty());
	}
}

TEST_CASE("shapes: the first 200 items decide") {
	json items = json::array();
	for(int i = 0; i < 260; ++i) items.push_back({{"name", "n" + std::to_string(i)}, {"due", "2026-01-02"}});
	for(int i = 200; i < 260; ++i) items[static_cast<std::size_t>(i)]["due"] = "soon"; // past the sample: unseen
	const Shape shape = Built(listScreen(items)).only().shape;
	CHECK(shape.count == 260u);
	CHECK(field(shape, "due").type == ShapeFieldType::Date);
	CHECK(role(shape, "date") == "due");

	items[10]["due"] = "soon"; // inside it: no date
	CHECK(field(Built(listScreen(items)).only().shape, "due").type != ShapeFieldType::Date);
}

TEST_CASE("shapes: an application's role, through the registry") {
	Built built(listScreen(json::parse(R"([ { "name": "a", "isbn": "978-0" }, { "name": "b", "isbn": "978-1" } ])")));
	built.runtime.shapes().registerRole("isbn",
	                                    [](const affresco::format::ShapeField& field) { return field.name == "isbn"; });
	const Shape shape = built.only().shape;
	CHECK(role(shape, "isbn") == "isbn");
	CHECK(role(shape, "title") == "name");
}

TEST_CASE("shapes: nothing is inferred while the screen updates, only when asked") {
	Built built(boardScreen());
	const affresco::format::UpdateStatistics before = built.runtime.lastUpdate();
	REQUIRE(built.runtime.collections().size() == 1u);
	CHECK(built.runtime.collectionAt(*built.runtime.find("board")->children()[0]));
	built.window->render();
	const affresco::format::UpdateStatistics& after = built.runtime.lastUpdate();
	CHECK(after.updates == before.updates);
	CHECK(after.nodesEvaluated == before.nodesEvaluated);
	CHECK(after.rowsExpanded == before.rowsExpanded);
	CHECK(after.computedEvaluated == before.computedEvaluated);
}
