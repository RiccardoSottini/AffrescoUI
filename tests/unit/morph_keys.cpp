/// @file
/// The morph key of every panel built (format/src/morph/MorphKeys.hpp), in JSON and in programs: what keeps it
/// across an insert above, a reorder, a move to another list, a component's instances, a full or a partial update,
/// and a program built again in part or in full; and what never makes one (an author's id inside a row).

#include "Headless.hpp"
#include "MorphKeys.hpp"

#include <affresco/affresco.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/lisp/Document.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
namespace format = affresco::format;

namespace {

using Keys = std::vector<std::uint64_t>; ///< Morph keys, in order.

/// A screen on a headless window, with a manual clock.
struct Built {
	ManualClock clock;                                                                ///< The window's clock.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock); ///< Outlives the screen.
	affresco::Screen screen;                                                          ///< The screen.

	/// Builds a screen and shows its first frame.
	/// @param loaded The screen, not yet built.
	explicit Built(affresco::Screen loaded) : screen(std::move(loaded)) {
		screen.build(*window);
		window->render();
	}

	/// Builds a screen from its text and shows its first frame.
	/// @param document The screen.
	explicit Built(std::string_view document) : Built(affresco::Screen::fromString(document)) {}

	/// Applies a revision, which must apply, and shows a frame.
	/// @param revision The revision.
	void revise(std::string_view revision) {
		std::string error;
		INFO(revision);
		CHECK_MESSAGE(screen.applyRevision(revision, &error), error);
		window->render();
	}

	/// Reverts the latest revision, which must revert, and shows a frame.
	void undo() {
		CHECK(screen.undo());
		window->render();
	}

	/// Runs an action as if the root triggered it, then shows a frame.
	/// @param action The action.
	void run(std::string_view action) {
		screen.runAction(action, window->root());
		window->render();
	}

	/// A panel, by id, which must be there.
	/// @param id The id.
	/// @return The panel.
	[[nodiscard]] affresco::Panel& at(std::string_view id) {
		affresco::Panel* panel = screen.find(id);
		REQUIRE(panel != nullptr);
		return *panel;
	}

	/// The window's root panel.
	/// @return It.
	[[nodiscard]] affresco::Panel& root() const { return window->root(); }

	/// The morph keys of a panel's children.
	/// @param id The panel's id.
	/// @return Them, in order.
	[[nodiscard]] Keys keys(std::string_view id) {
		Keys found;
		for(const auto& child : at(id).children()) found.push_back(child->morphKey());
		return found;
	}
};

/// A program's document: one file, app.lisp.
/// @param text The program.
/// @return The document, as text.
std::string program(std::string_view text) { return affresco::lisp::sourceDocument(text, "app.lisp").dump(); }

/// The text a label shows.
/// @param panel The label.
/// @return Its text, or "" if it isn't one.
std::string textOf(const affresco::Panel& panel) {
	const auto* label = dynamic_cast<const affresco::Label*>(&panel);
	return label ? std::string(label->text()) : std::string();
}

/// Every panel below one whose first child is a label, by that label's text: its key and its label's.
/// @param panel Where to look.
/// @param found Gets them.
void rowsByText(const affresco::Panel& panel, std::map<std::string, std::pair<std::uint64_t, std::uint64_t>>& found) {
	for(const auto& child : panel.children()) {
		if(!child->children().empty()) {
			const std::string text = textOf(*child->children().front());
			if(!text.empty()) found[text] = {child->morphKey(), child->children().front()->morphKey()};
		}
		rowsByText(*child, found);
	}
}

/// rowsByText(), as a value.
/// @param panel Where to look.
/// @return The rows by text.
std::map<std::string, std::pair<std::uint64_t, std::uint64_t>> rowsByText(const affresco::Panel& panel) {
	std::map<std::string, std::pair<std::uint64_t, std::uint64_t>> found;
	rowsByText(panel, found);
	return found;
}

/// Every morph key of a tree, in order, depth first.
/// @param panel Its root.
/// @param keys Gets them.
void allKeys(const affresco::Panel& panel, Keys& keys) {
	keys.push_back(panel.morphKey());
	for(const auto& child : panel.children()) allKeys(*child, keys);
}

/// allKeys(), as a value.
/// @param panel The tree's root.
/// @return Its keys.
Keys allKeys(const affresco::Panel& panel) {
	Keys keys;
	allKeys(panel, keys);
	return keys;
}

/// The last @p count keys of a list.
/// @param keys The list.
/// @param count How many.
/// @return Them.
Keys last(const Keys& keys, std::size_t count) {
	return {keys.end() - static_cast<std::ptrdiff_t>(std::min(count, keys.size())), keys.end()};
}

/// A screen with a list of unkeyed children of two types.
constexpr std::string_view plainList = R"json({"format": "affrescoui-screen", "version": 2,
	"root": { "type": "column", "children": [{ "type": "column", "id": "list", "children": [
		{ "type": "label", "text": "a" }, { "type": "label", "text": "b" }, { "type": "checkbox", "text": "c" }
	] }] } })json";

/// The same, as a program.
constexpr std::string_view plainProgram = R"lisp((defscreen main "A list."
  (column (column#list (label :text "a") (label :text "b") (checkbox :text "c"))))
)lisp";

/// Rows of items with ids, in a keyed repeat ("keyed") and an unkeyed one ("plain").
constexpr std::string_view rowsScreen = R"json({"format": "affrescoui-screen", "version": 2,
	"state": { "items": [{ "id": "a" }, { "id": "b" }, { "id": "c" }] },
	"actions": {
		"reverse": [{ "set": "state.items", "to": [{ "id": "c" }, { "id": "b" }, { "id": "a" }] }],
		"front": [{ "set": "state.items", "to": [{ "id": "z" }, { "id": "a" }, { "id": "b" }, { "id": "c" }] }],
		"drop": [{ "remove": "state.items", "at": 0 }],
		"mark": [{ "set": "state.items[1].done", "to": true }]
	},
	"root": { "type": "column", "children": [
		{ "type": "column", "id": "keyed", "children": [{ "type": "panel", "id": "row",
			"repeat": { "for": "item", "in": "state.items", "key": "{{'k' + item.id}}" },
			"children": [{ "type": "label", "text": "{{'K' + item.id}}" }, { "type": "panel" }] }] },
		{ "type": "column", "id": "plain", "children": [{ "type": "panel",
			"repeat": { "for": "item", "in": "state.items" },
			"children": [{ "type": "label", "text": "{{'P' + item.id}}" }, { "type": "panel" }] }] }
	] } })json";

} // namespace

TEST_CASE("morph keys: a child keeps its key when a sibling of another type, or with an id, comes above it") {
	Built json(plainList);
	const Keys before = json.keys("list");
	REQUIRE(before.size() == 3U);
	CHECK(std::ranges::find(before, 0U) == before.end());
	CHECK(before[0] != before[1]);
	json.revise(R"({"add": {"#list/children/0": {"type": "panel"}}})");
	CHECK(last(json.keys("list"), 3U) == before);
	json.undo(); // the whole tree built again
	CHECK(json.keys("list") == before);
	json.revise(R"({"add": {"#list/children/0": {"type": "label", "id": "top", "text": "t"}}})");
	CHECK(last(json.keys("list"), 3U) == before);
	CHECK(json.at("top").morphKey() == format::morphIdKey("top"));

	Built lisp(program(plainProgram));
	const Keys written = lisp.keys("list");
	REQUIRE(written.size() == 3U);
	lisp.revise(json::object({{"set",
	                           {{"/program/app.lisp/main",
	                             "(defscreen main \"A list.\"\n  (column (column#list (panel) (label :text \"a\") "
	                             "(label :text \"b\") (checkbox :text \"c\"))))"}}}})
	                .dump());
	CHECK(lisp.keys("list").size() == 4U);
	CHECK(last(lisp.keys("list"), 3U) == written);
}

TEST_CASE("morph keys: a row keeps its key, and so does what is inside it, when its list is reordered") {
	Built built(rowsScreen);
	const auto before = rowsByText(built.root());
	REQUIRE(before.size() == 6U);
	CHECK(before.at("Ka").first != format::morphIdKey("row")); // an author's id inside a row
	CHECK(before.at("Ka").first != before.at("Kb").first);
	CHECK(before.at("Pa").first != before.at("Pb").first);
	CHECK(before.at("Ka").second != before.at("Kb").second); // the same template, another row
	built.run("reverse");
	CHECK(rowsByText(built.root()) == before);
	built.run("reverse");
	CHECK(rowsByText(built.root()) == before);
}

TEST_CASE("morph keys: rows inserted or removed partly leave the others' keys, and an update inside one builds none") {
	Built built(rowsScreen);
	const auto before = rowsByText(built.root());
	built.run("front");
	const auto after = rowsByText(built.root());
	for(const char* text : {"Ka", "Kb", "Kc", "Pa", "Pb", "Pc"}) CHECK(after.at(text) == before.at(text));
	CHECK(after.contains("Kz"));
	built.run("drop");
	CHECK(rowsByText(built.root()) == before);

	const Keys whole = allKeys(built.root());
	built.run("mark");
	CHECK(built.screen.lastUpdate().panelsCreated == 0U);
	CHECK(allKeys(built.root()) == whole);
}

TEST_CASE("morph keys: a card moved to another column of one template keeps its key") {
	Built built(R"json({"format": "affrescoui-screen", "version": 2,
		"state": { "columns": [
			{ "name": "todo", "cards": [{ "id": "c1" }, { "id": "c2" }] },
			{ "name": "done", "cards": [{ "id": "c3" }] } ] },
		"actions": { "move": [{ "set": "state.columns", "to": [
			{ "name": "todo", "cards": [{ "id": "c1" }] },
			{ "name": "done", "cards": [{ "id": "c2" }, { "id": "c3" }] } ] }] },
		"root": { "type": "row", "id": "board", "children": [{ "type": "column",
			"repeat": { "for": "column", "in": "state.columns", "key": "{{column.name}}" },
			"children": [{ "type": "panel", "repeat": { "for": "card", "in": "column.cards" },
				"children": [{ "type": "label", "text": "{{card.id}}" }] }] }] } })json");
	const auto before = rowsByText(built.root());
	REQUIRE(before.size() == 3U);
	built.run("move");
	CHECK(rowsByText(built.root()) == before);
}

TEST_CASE("morph keys: a card named by its ref, moved to another column, keeps its key") {
	Built built(R"json({"format": "affrescoui-screen", "version": 2,
		"state": { "columns": [
			{ "name": "todo", "cards": [{ "ref": "c1" }, { "ref": "c2" }] },
			{ "name": "done", "cards": [{ "ref": "c3" }] } ] },
		"actions": { "move": [{ "set": "state.columns", "to": [
			{ "name": "todo", "cards": [{ "ref": "c1" }] },
			{ "name": "done", "cards": [{ "ref": "c2" }, { "ref": "c3" }] } ] }] },
		"root": { "type": "row", "id": "board", "children": [{ "type": "column",
			"repeat": { "for": "column", "in": "state.columns", "key": "{{column.name}}" },
			"children": [{ "type": "panel", "repeat": { "for": "card", "in": "column.cards" },
				"children": [{ "type": "label", "text": "{{card.ref}}" }] }] }] } })json");
	const auto before = rowsByText(built.root());
	REQUIRE(before.size() == 3U);
	built.run("move");
	CHECK(rowsByText(built.root()) == before);
}

TEST_CASE("morph keys: an item's identity is its id, else its ref, and never its key") {
	using affresco::format::morphItemIdentity;
	const std::uint64_t address = affresco::format::morphHash(affresco::format::morphSeed, "list");
	CHECK(morphItemIdentity(address, json{{"ref", "a"}}) != 0U);
	CHECK(morphItemIdentity(address, json{{"id", "a"}, {"ref", "b"}}) == morphItemIdentity(address, json{{"id", "a"}}));
	CHECK(morphItemIdentity(address, json{{"id", true}, {"ref", 4}}) == morphItemIdentity(address, json{{"ref", 4}}));
	CHECK(morphItemIdentity(address, json{{"ref", "a"}}) != morphItemIdentity(address, json{{"id", "a"}}));
	CHECK(morphItemIdentity(address, json{{"ref", json::array({1})}}) == 0U);
	CHECK(morphItemIdentity(address, json{{"key", "a"}}) == 0U);
}

TEST_CASE("morph keys: two instances of a component differ inside, and each keeps its keys when built again") {
	Built built(R"json({"format": "affrescoui-screen", "version": 2,
		"components": { "card": { "params": { "label": "" }, "node": { "type": "panel", "id": "inner",
			"children": [{ "type": "label", "text": "{{label}}" }, { "type": "checkbox", "text": "x" }] } } },
		"root": { "type": "column", "id": "cards", "children": [
			{ "use": "card", "with": { "label": "one" } }, { "use": "card", "with": { "label": "two" } }
		] } })json");
	const auto before = rowsByText(built.root());
	REQUIRE(before.size() == 2U);
	CHECK(before.at("one").first != before.at("two").first);
	CHECK(before.at("one").second != before.at("two").second);
	CHECK(before.at("one").first != format::morphIdKey("inner")); // a component's own id is every instance's
	const Keys whole = allKeys(built.root());
	built.revise(R"({"add": {"#cards/children/0": {"type": "label", "text": "above"}}})");
	CHECK(rowsByText(built.root()).at("one") == before.at("one"));
	CHECK(rowsByText(built.root()).at("two") == before.at("two"));
	built.undo();
	CHECK(allKeys(built.root()) == whole);
}

TEST_CASE("morph keys: a program built again in part or in full keeps its keys") {
	constexpr std::string_view text = R"lisp((defview card-view "A card." [card]
  `(panel (label :text ~card.id) (panel)))

(defscreen main "Cards." :state {:cards [{:id "a"} {:id "b"}]}
  (column#cards ~(repeat [card state.cards] (card-view card)) (label :text "end")))
)lisp";
	Built built(program(text));
	const Keys whole = allKeys(built.root());
	const auto before = rowsByText(built.root());
	REQUIRE(before.size() == 2U);
	built.revise(json::object({{"set",
	                            {{"/program/app.lisp/card-view",
	                              "(defview card-view \"A card.\" [card]\n  `(panel (label :text ~card.id) "
	                              "(panel :width 3)))"}}}})
	                 .dump()); // in part: the view
	CHECK(rowsByText(built.root()) == before);
	CHECK(allKeys(built.root()) == whole);
	built.undo(); // in full
	CHECK(allKeys(built.root()) == whole);
}

TEST_CASE("morph keys: rows of one key share it, an author id keys as evaluated, and an id inside a row never") {
	Built built(R"json({"format": "affrescoui-screen", "version": 2, "state": { "items": [1, 2], "twins": ["a", "a"] },
		"root": { "type": "column", "id": "list", "children": [
			{ "type": "label", "repeat": { "for": "twin", "in": "state.twins", "key": "{{twin}}" }, "text": "{{twin}}" },
			{ "type": "label", "id": "{{'com' + 'puted'}}", "text": "c" },
			{ "type": "label", "id": "row", "repeat": { "for": "item", "in": "state.items" }, "text": "{{item}}" }
		] } })json");
	const Keys keys = built.keys("list");
	REQUIRE(keys.size() == 5U);
	CHECK(keys[1] == keys[0]); // a duplicate: legal, and Morph matches neither
	CHECK(keys[2] == format::morphIdKey("computed"));
	CHECK(keys[3] != format::morphIdKey("row"));
	CHECK(keys[3] != keys[4]);
}

TEST_CASE("morph keys: Flow's board, in JSON and in Lisp, keeps its keys within each notation") {
	for(const char* notation : {"json", "lisp"}) {
		INFO(notation);
		const std::filesystem::path app = std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "flow" / notation;
		const Built built(affresco::Screen::fromApp(app, {}, affresco::Screen::History::InMemory));
		const Keys whole = allKeys(built.root());
		CHECK(std::ranges::count(whole, 0U) * 2 < std::ranges::ssize(whole)); // keyed: all the panels the board built
		const Built again(affresco::Screen::fromApp(app, {}, affresco::Screen::History::InMemory));
		CHECK(allKeys(again.root()) == whole);
	}
}

namespace {

/// A list of rows, after a panel of their type, each with rows of its own: a row without an item id numbered by
/// type, and those inside a row by their place in it. Unkeyed rows change in part only at the end of their list (as a
/// full update matches them by place), and a row whose item loses its id is numbered from then on.
/// @param items The rows' items.
/// @return The screen.
std::string numberedRows(const json& items) {
	json screen = json::parse(R"json({"format": "affrescoui-screen", "version": 2,
		"actions": {
			"push": [{ "set": "state.items", "to": "{{concat(state.items, [{'n': 9, 'on': true, 'xs': [7, 8]}])}}" }],
			"hide": [{ "set": "state.items[3].on", "to": false }],
			"drop": [{ "remove": "state.items", "at": 3 }],
			"unname": [{ "set": "state.items[0].id", "to": null }]
		},
		"root": { "type": "column", "children": [{ "type": "column", "id": "list", "children": [
			{ "type": "panel" },
			{ "type": "panel", "repeat": { "for": "item", "in": "state.items" }, "when": "{{item.on}}",
				"children": [{ "type": "label", "text": "{{item.n}}" },
					{ "type": "panel", "repeat": { "for": "x", "in": "item.xs" } }] }
		] }] } })json");
	screen["state"] = {{"items", items}};
	return screen.dump();
}

} // namespace

TEST_CASE("morph keys: a partial update leaves the keys a full build of the same state gives") {
	Built built(numberedRows(json::parse(R"([{"id": "a", "n": 1, "on": true, "xs": [1, 2]},
		{"n": 2, "on": true, "xs": [3]}, {"n": 3, "on": true, "xs": []}])")));
	for(const auto& [action, changes] : {std::pair{"push", true}, {"hide", true}, {"drop", false}, {"unname", true}}) {
		INFO(action); // "drop" removes the row "hide" hid: no panel changes
		const Keys before = allKeys(built.root());
		built.run(action);
		const Built fresh(numberedRows(json::parse(built.screen.stateJson())["items"]));
		CHECK(allKeys(built.root()) == allKeys(fresh.root()));
		CHECK((allKeys(built.root()) != before) == changes);
	}
}

TEST_CASE("morph keys: a row's key and its item's id hash their compact JSON text") {
	using affresco::format::morphHash;
	const std::uint64_t address = morphHash(affresco::format::morphSeed, "list");
	for(const char* text : {R"("a")", R"("q\"uote")", R"("tab\t")", R"("caffè")", "7", "-12", "18446744073709551615",
	                        "2.5", "true", "null", R"([1,"a"])", R"({"x":1})"}) {
		INFO(text);
		const json key = json::parse(text);
		CHECK(affresco::format::morphRowKey(address, key) == morphHash(morphHash(address, "key:"), key.dump()));
		if(key.is_string() || key.is_number())
			CHECK(affresco::format::morphItemIdentity(address, json{{"id", key}}) ==
			      morphHash(morphHash(address, "id:"), key.dump()));
	}
	CHECK(affresco::format::morphItemIdentity(address, json{{"id", true}}) == 0U);
	CHECK(affresco::format::morphItemIdentity(address, json::array({1})) == 0U);
}

// Before, a row's key or its item's id that wasn't valid UTF-8 (a text cut by bytes) threw nlohmann's type_error out of
// the build: a document's `slice` could make one, and a plain repeat over such items failed to build
TEST_CASE("morph keys: a row's key or its item's id that isn't valid UTF-8 still keys it, and twice the same") {
	using affresco::format::morphHash;
	const std::uint64_t address = morphHash(affresco::format::morphSeed, "list");
	const json cut = std::string("caf\xc3");
	CHECK_NOTHROW(static_cast<void>(affresco::format::morphRowKey(address, cut)));
	CHECK(affresco::format::morphRowKey(address, cut) == affresco::format::morphRowKey(address, cut));
	CHECK_NOTHROW(static_cast<void>(affresco::format::morphItemIdentity(address, json{{"id", cut}})));
	CHECK(affresco::format::morphItemIdentity(address, json{{"id", cut}}) != 0U);

	Built built(R"json({"format": "affrescoui-screen", "version": 2,
		"state": { "items": [{ "id": "a" }] },
		"actions": { "cut": [{ "set": "state.items", "to": [{ "id": "{{slice('caf\u00e9', 0, 4)}}" }, { "id": "b" }] }] },
		"root": { "type": "column", "id": "plain", "children": [{ "type": "label",
			"repeat": { "for": "item", "in": "state.items" }, "text": "{{'P' + item.id}}" }] } })json");
	built.run("cut");
	CHECK(built.at("plain").children().size() == 2U);
}
