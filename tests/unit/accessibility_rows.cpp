/// @file
/// The parts panels draw without a panel of their own, in the accessibility tree (render's src/lists/ListAccess.cpp):
/// the rows of lists and trees and the cells of tables, only those near the view, each with its place among all of
/// them, and the actions asked of them; panels that scrolling hides, brought into view when they are asked something;
/// and values given to text fields and sliders.

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/ListView.hpp>
#include <affresco/render/TableView.hpp>
#include <affresco/render/TreeView.hpp>

#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using affresco::AccessibleAction;
using affresco::AccessibleNode;
using affresco::AccessiblePart;
using affresco::ItemList;
using affresco::json;
using affresco::ListItem;
using affresco::ListView;
using affresco::performAccessibleAction;
using affresco::px;
using affresco::TableView;
using affresco::TreeView;
using affresco::Window;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// A window of 400 by 300 with one list of a kind filling it.
/// @tparam List The kind.
template <class List> struct Holding {
	ManualClock clock;                                                     ///< The window's time.
	std::unique_ptr<Window> window{createHeadlessWindow(400, 300, clock)}; ///< The window.
	List* list = &window->root().add<List>();                              ///< The list.

	/// Fills it with items named "Item 0", "Item 1" and so on, with the ids "0", "1"...
	/// @param count How many.
	explicit Holding(std::size_t count = 0) {
		list->setSize(px(400), px(300));
		list->setRowHeight(30.0F);
		std::vector<ListItem> items(count);
		for(std::size_t i = 0; i < count; ++i) {
			items[i].id = std::to_string(i);
			items[i].cells = {"Item " + std::to_string(i), std::to_string(count - i)};
			items[i].end = i + 1;
		}
		list->setModel(std::make_shared<const ItemList>(std::move(items)));
		window->render();
	}
	/// The list's element.
	/// @return It.
	[[nodiscard]] AccessibleNode element() {
		window->render();
		AccessibleNode tree = affresco::accessibilityTree(window->root());
		REQUIRE(tree.children.size() == 1);
		return std::move(tree.children.front());
	}
};

/// Whether an element allows an action.
/// @param node The element.
/// @param action The action.
/// @return Whether its flags have it.
bool allows(const AccessibleNode& node, AccessibleAction action) {
	return (node.actions & static_cast<std::uint8_t>(action)) != 0;
}

/// The child of an element with a name.
/// @param node The element.
/// @param name The name.
/// @return It; an empty one when there is none.
AccessibleNode named(const AccessibleNode& node, std::string_view name) {
	for(const AccessibleNode& child : node.children)
		if(child.name == name) return child;
	return {};
}

} // namespace

TEST_CASE("accessibility: a list's rows near the view are elements, each with its place among all of them") {
	Holding<ListView> holding(1000);
	const AccessibleNode list = holding.element();
	CHECK(list.role == "listbox");
	CHECK(list.children.size() >= 10); // 10 rows fill it
	CHECK(list.children.size() < 40);  // the others aren't told
	const AccessibleNode& first = list.children.front();
	CHECK(first.role == "option");
	CHECK(first.name == "Item 0");
	CHECK(first.position == 1);
	CHECK(first.setSize == 1000);
	CHECK(first.state.selected == false);
	CHECK(first.inView);
	CHECK(first.bounds == affresco::Rect{0.0F, 0.0F, 400.0F, 30.0F});
	CHECK_FALSE(list.children.back().inView);
	CHECK(allows(first, AccessibleAction::Press));
	CHECK(allows(first, AccessibleAction::Reveal));

	// Scrolled, the rows told are those in view now, and one still there keeps its id
	const std::uint64_t id = named(list, "Item 9").id;
	holding.list->scrollToRow(15);
	const AccessibleNode moved = holding.element();
	CHECK(named(moved, "Item 9").id == id);
	CHECK(named(moved, "Item 9").position == 10);
	CHECK(id % 4U == 2U);      // no panel's id, nor a text run's
	CHECK(id < (1ULL << 53U)); // a number a page can hold
}

TEST_CASE("accessibility: pressing a row selects it, and focusing one only moves the cursor") {
	Holding<ListView> holding(100);
	holding.list->setAccessibleRole("list");
	std::vector<std::string> selected;
	holding.list->onSelectionChanged.connect([&](const std::vector<std::string>& ids) { selected = ids; });
	CHECK(holding.element().children.front().role == "listitem");

	CHECK(performAccessibleAction(*holding.window, *holding.list, AccessiblePart{"3"}, AccessibleAction::Press));
	CHECK(selected == std::vector<std::string>{"3"});
	AccessibleNode list = holding.element();
	CHECK(named(list, "Item 3").state.selected == true);
	CHECK(named(list, "Item 3").focused); // the list has the focus: its cursor is on this row

	CHECK(performAccessibleAction(*holding.window, *holding.list, AccessiblePart{"12"}, AccessibleAction::Focus));
	list = holding.element();
	CHECK(named(list, "Item 12").focused);
	CHECK(named(list, "Item 12").inView);
	CHECK_FALSE(named(list, "Item 3").focused);
	CHECK(selected == std::vector<std::string>{"3"});
	CHECK_FALSE(
	    performAccessibleAction(*holding.window, *holding.list, AccessiblePart{"none"}, AccessibleAction::Press));
}

TEST_CASE("accessibility: a tree's rows tell their level, their folder's items and whether they are open") {
	Holding<TreeView> holding;
	std::vector<ListItem> items(5);
	const std::vector<std::string> ids{"src", "main", "lib", "deep", "readme"};
	const std::vector<std::uint32_t> depths{0, 1, 1, 2, 0};
	const std::vector<std::size_t> ends{4, 2, 4, 4, 5};
	for(std::size_t i = 0; i < items.size(); ++i) {
		items[i].id = ids[i];
		items[i].cells = {ids[i]};
		items[i].depth = depths[i];
		items[i].end = ends[i];
		items[i].expandable = ends[i] > i + 1;
	}
	holding.list->setModel(std::make_shared<const ItemList>(std::move(items)));

	AccessibleNode tree = holding.element();
	CHECK(tree.role == "tree");
	REQUIRE(tree.children.size() == 2);
	CHECK(tree.children[0].role == "treeitem");
	CHECK(tree.children[0].state.expanded == false);
	CHECK(tree.children[0].level == 1);
	CHECK(tree.children[1].position == 2);
	CHECK(tree.children[1].setSize == 2);
	CHECK_FALSE(tree.children[1].state.expanded.has_value());
	CHECK_FALSE(allows(tree.children[1], AccessibleAction::Expand));

	CHECK(performAccessibleAction(*holding.window, *holding.list, AccessiblePart{"src"}, AccessibleAction::Expand));
	tree = holding.element();
	REQUIRE(tree.children.size() == 4);
	CHECK(tree.children[0].state.expanded == true);
	CHECK(named(tree, "lib").level == 2);
	CHECK(named(tree, "lib").position == 2);
	CHECK(named(tree, "lib").setSize == 2);
	CHECK(named(tree, "readme").position == 2); // of the top level's two
	CHECK(performAccessibleAction(*holding.window, *holding.list, AccessiblePart{"src"}, AccessibleAction::Collapse));
	CHECK(holding.element().children.size() == 2);
}

TEST_CASE("accessibility: a table has its header and its cells, and a header sorts") {
	Holding<TableView> holding(50);
	holding.list->setColumns({{"name", "Name", 200.0F}, {"left", "Left", 100.0F}});
	AccessibleNode table = holding.element();
	CHECK(table.role == "grid");
	REQUIRE(table.children.size() > 2);
	const AccessibleNode& header = table.children[0];
	CHECK(header.role == "row");
	REQUIRE(header.children.size() == 2);
	CHECK(header.children[1].role == "columnheader");
	CHECK(header.children[1].name == "Left");
	CHECK(header.children[1].column == 2);
	CHECK_FALSE(header.children[1].descending.has_value());
	const AccessibleNode& row = table.children[1];
	CHECK(row.role == "row");
	CHECK(row.position == 1);
	CHECK(row.setSize == 50);
	REQUIRE(row.children.size() == 2);
	CHECK(row.children[0].role == "gridcell");
	CHECK(row.children[0].name == "Item 0");
	CHECK(row.children[1].name == "50");

	const auto part = header.children[1].part;
	REQUIRE(part);
	if(part) CHECK(performAccessibleAction(*holding.window, *holding.list, *part, AccessibleAction::Press));
	table = holding.element();
	CHECK(table.children[0].children[1].descending == false);
	CHECK(table.children[1].children[1].name == "1"); // the least first
	holding.list->setAccessibleRole("table");
	CHECK(holding.element().children[1].children[0].role == "cell");
}

TEST_CASE("accessibility: a button scrolling hides is told, and pressing it scrolls to it first") {
	const ManualClock clock;
	const std::unique_ptr<Window> window = createHeadlessWindow(200, 200, clock);
	const json screen = json::parse(R"json({
		"format": "affrescoui-screen", "version": 2, "state": { "pressed": -1 },
		"root": { "id": "root", "children": [{ "id": "all", "type": "column", "fill": true, "scroll": "vertical", "children": [
			{ "repeat": { "for": "n", "in": "{{range(20)}}", "key": "{{n}}" }, "id": "b", "role": "button",
			  "label": "Button {{n}}", "width": 100, "height": 50, "shrink": 0,
			  "onClick": [{ "set": "state.pressed", "to": "{{n}}" }] }
		] }] }
	})json");
	affresco::Screen built = affresco::Screen::fromString(screen.dump());
	built.build(*window);
	window->render();
	const AccessibleNode tree = affresco::accessibilityTree(window->root());
	const AccessibleNode next = named(tree, "Button 5"); // the window shows four
	REQUIRE(next.panel);
	CHECK_FALSE(next.inView);
	CHECK(next.position == 0); // buttons have no place among others
	CHECK(allows(next, AccessibleAction::Reveal));
	CHECK(named(tree, "Button 19").panel == nullptr); // too far
	CHECK(performAccessibleAction(*window, *next.panel, AccessibleAction::Press));
	window->render();
	CHECK(json::parse(built.stateJson())["pressed"] == 5);
	CHECK(next.panel->isShown());
}

TEST_CASE("accessibility: a value given to a field keeps the field's rules, and a password is never told") {
	const ManualClock clock;
	const std::unique_ptr<Window> window = createHeadlessWindow(300, 300, clock);
	affresco::Screen built = affresco::Screen::fromString(R"json({
		"format": "affrescoui-screen", "version": 2,
		"state": { "code": "12", "secret": "hunter2", "volume": 4, "notes": "one" },
		"root": { "id": "root", "type": "column", "children": [
			{ "id": "code", "type": "textarea", "bind": "state.code", "accept": "digits", "maxLength": 4,
			  "placeholder": "Code", "width": 100, "height": 24 },
			{ "id": "secret", "type": "textarea", "bind": "state.secret", "secret": true, "role": "searchbox",
			  "label": "Password", "width": 100, "height": 24 },
			{ "id": "hidden", "type": "textarea", "bind": "state.secret", "secret": true, "role": "combobox",
			  "width": 100, "height": 24 },
			{ "id": "volume", "type": "slider", "bind": "state.volume", "min": 0, "max": 10, "step": 1, "width": 100,
			  "height": 20 },
			{ "id": "notes", "type": "editor", "bind": "state.notes", "width": 200, "height": 60 }
		] }
	})json");
	built.build(*window);
	window->render();
	const auto state = [&] {
		window->render();
		return json::parse(built.stateJson());
	};
	const auto give = [&](const char* id, std::string_view value) {
		return affresco::setAccessibleValue(*window, *built.find(id), value);
	};
	CHECK(give("code", "98a765"));
	CHECK(state()["code"] == "9876");
	CHECK(give("code", ""));
	CHECK(state()["code"] == "");
	CHECK(give("volume", "7"));
	CHECK(state()["volume"] == 7);
	CHECK_FALSE(give("volume", "loud"));
	CHECK(give("notes", "two\nlines"));
	CHECK(state()["notes"] == "two\nlines");
	CHECK_FALSE(give("root", "x"));

	const AccessibleNode tree = affresco::accessibilityTree(window->root());
	REQUIRE(tree.children.size() == 5);
	CHECK(tree.children[0].placeholder == "Code");
	CHECK(tree.children[0].entry == affresco::TextEntry::Number);
	CHECK(tree.children[1].entry == affresco::TextEntry::Password);
	CHECK(tree.children[1].name == "Password");
	for(const std::size_t i : {std::size_t{1}, std::size_t{2}}) {
		CHECK(tree.children[i].value.empty());
		CHECK(tree.children[i].name.find("hunter2") == std::string::npos);
	}
	CHECK(affresco::accessibleName(*built.find("hidden")).empty());
}

TEST_CASE("accessibility: icons aren't read, and what holds others is named only by a label") {
	const ManualClock clock;
	const std::unique_ptr<Window> window = createHeadlessWindow(300, 300, clock);
	affresco::Screen built = affresco::Screen::fromString(R"json({
		"format": "affrescoui-screen", "version": 2,
		"root": { "id": "root", "type": "column", "children": [
			{ "id": "save", "role": "button", "children": [{ "id": "icon", "type": "label", "text": "\uE001 Save" }] },
			{ "id": "alone", "type": "label", "text": "\uE001" },
			{ "id": "menu", "role": "menu", "children": [
				{ "id": "cut", "role": "menuitem", "children": [{ "id": "cut-text", "type": "label", "text": "Cut" }] },
				{ "id": "copy", "role": "menuitem", "children": [{ "id": "copy-text", "type": "label", "text": "Copy" }] }
			] },
			{ "id": "ask", "role": "dialog", "children": [
				{ "id": "title", "type": "label", "text": "Delete it?" }, { "id": "body", "type": "label", "text": "For good." }
			] }
		] }
	})json");
	built.build(*window);
	window->render();
	const AccessibleNode tree = affresco::accessibilityTree(window->root());
	REQUIRE(tree.children.size() == 3); // the icon alone says nothing
	CHECK(tree.children[0].name == "Save");
	CHECK(tree.children[0].namedByContent);
	CHECK(tree.children[1].name.empty());
	REQUIRE(tree.children[1].children.size() == 2);
	CHECK(tree.children[1].children[1].position == 2);
	CHECK(tree.children[1].children[1].setSize == 2);
	CHECK(tree.children[2].name == "Delete it?");
	CHECK_FALSE(tree.children[2].namedByContent);
}
