/// @file
/// AccessibilityReader: what changed in a window's accessibility tree since it was last read, by ids that last.

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/AccessibilityReader.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using affresco::AccessibilityReader;
using affresco::AccessibleAction;
using affresco::AccessibleChanges;
using affresco::AccessibleElement;
using affresco::AccessibleNode;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// A screen with a list of tasks, a field and a button that adds one.
constexpr const char* tasksScreen = R"json({
	"format": "affrescoui-screen", "version": 2, "window": { "title": "Tasks" },
	"state": { "tasks": ["Milk", "Bread", "Tea"], "draft": "" },
	"actions": { "swap": [{ "set": "state.tasks", "to": ["Tea", "Milk"] }],
	             "less": [{ "set": "state.tasks", "to": ["Tea"] }] },
	"root": { "id": "root", "type": "column", "children": [
		{ "id": "tasks", "role": "list", "label": "Tasks", "type": "column", "width": 100, "height": 60,
		  "children": [
			{ "repeat": { "for": "task", "in": "{{state.tasks}}", "key": "{{task}}" }, "role": "listitem", "label": "{{task}}",
			  "width": 100, "height": 20, "children": [{ "type": "label", "text": "{{task}}" }] }
		] },
		{ "id": "draft", "type": "textarea", "bind": "state.draft", "label": "New task", "width": 100, "height": 24 },
		{ "id": "clear", "role": "button", "label": "Clear", "width": 60, "height": 24,
		  "onClick": [{ "set": "state.tasks", "to": [] }] }
	] }
})json";

/// The screen in a headless window, with a reader.
struct Reading {
	ManualClock clock;                                                               ///< The window's time.
	std::unique_ptr<affresco::Window> window{createHeadlessWindow(400, 300, clock)}; ///< The window.
	affresco::Screen screen{affresco::Screen::fromString(tasksScreen)};              ///< The screen.
	AccessibilityReader reader;                                                      ///< The reader.

	/// Builds the screen.
	/// @param shape What the reader does to each tree.
	explicit Reading(AccessibilityReader::Shape shape = {}) : reader(*window, std::move(shape)) {
		screen.build(*window);
	}
	/// Reads the tree after a frame.
	/// @return What changed.
	const AccessibleChanges& read() {
		window->render();
		return reader.read();
	}
	/// The element of a node of the screen.
	/// @param id The node's id.
	/// @return Its id in the tree; 0 when the node isn't there.
	[[nodiscard]] std::uint64_t of(const std::string& id) {
		const affresco::Panel* panel = screen.find(id);
		return panel ? affresco::accessibleId(*panel) : 0;
	}
	/// The element of a task.
	/// @param name The task.
	/// @return Its id in the tree; 0 when it isn't there.
	[[nodiscard]] std::uint64_t task(const std::string& name) const {
		const std::vector<affresco::Panel*> found = affresco::findByRole(window->root(), "listitem", name);
		return found.empty() ? 0 : affresco::accessibleId(*found.front());
	}
};

/// Whether something changed in an element.
/// @param changes What changed.
/// @param id The element.
/// @return Whether it is among them.
bool changed(const AccessibleChanges& changes, std::uint64_t id) {
	return std::ranges::find(changes.changed, id, &AccessibleChanges::Changed::id) != changes.changed.end();
}

} // namespace

TEST_CASE("accessibility: a reader gives the whole tree once, then only what changed") {
	Reading reading;
	const AccessibleChanges first = reading.read();
	CHECK(first.changed.size() == reading.reader.size());
	CHECK(first.changed.size() == 10); // the window, the list, three items with a text each, the field, the button
	CHECK(first.changed.front().id == AccessibilityReader::windowId);
	CHECK(std::ranges::all_of(first.changed, &AccessibleChanges::Changed::added));
	for(std::size_t i = 1; i < first.changed.size(); ++i) { // each after the one it is in
		const AccessibleElement* element = reading.reader.find(first.changed[i].id);
		REQUIRE(element);
		CHECK(std::ranges::any_of(first.changed.begin(), first.changed.begin() + static_cast<std::ptrdiff_t>(i),
		                          [&](const auto& before) { return before.id == element->parent; }));
	}
	CHECK(reading.reader.find(AccessibilityReader::windowId)->node.name == reading.window->title());
	CHECK(reading.read().empty());

	reading.window->setFocus(reading.screen.find("draft"));
	reading.window->routeChar({U'x'});
	const AccessibleChanges& typed = reading.read();
	CHECK(typed.changed.size() == 1);
	CHECK(changed(typed, reading.of("draft")));
	CHECK(typed.focusChanged);
	CHECK(reading.reader.focus() == reading.of("draft"));
	CHECK(reading.reader.find(reading.of("draft"))->node.value == "x");
}

TEST_CASE("accessibility: a reader tells the elements removed, moved and added, and keeps the others' ids") {
	Reading reading;
	reading.read();
	const std::uint64_t list = reading.of("tasks"), bread = reading.task("Bread"), milk = reading.task("Milk");
	reading.screen.runAction("swap", reading.window->root());
	const AccessibleChanges changes = reading.read();
	CHECK(changes.removed.size() == 2); // the item and its text
	CHECK(std::ranges::find(changes.removed, bread) != changes.removed.end());
	CHECK(changed(changes, list));
	CHECK(reading.reader.find(list)->children == std::vector<std::uint64_t>{reading.task("Tea"), milk});
	CHECK(reading.reader.find(bread) == nullptr);
	CHECK(std::ranges::none_of(changes.changed, &AccessibleChanges::Changed::added));
}

TEST_CASE("accessibility: a reader acts on its elements, and never on one that is gone") {
	Reading reading;
	reading.read();
	const std::uint64_t milk = reading.task("Milk");
	CHECK(reading.reader.setValue(reading.of("draft"), "Coffee"));
	reading.read();
	CHECK(reading.reader.find(reading.of("draft"))->node.value == "Coffee");
	CHECK(reading.reader.act(reading.of("clear"), AccessibleAction::Press));
	reading.window->render();
	CHECK_FALSE(reading.reader.act(milk, AccessibleAction::Press)); // still in the reader's table, not in the window
	reading.read();
	CHECK(reading.reader.find(milk) == nullptr);
	CHECK_FALSE(reading.reader.act(AccessibilityReader::windowId, AccessibleAction::Press));
	CHECK_FALSE(reading.reader.act(12345, AccessibleAction::Press));
}

TEST_CASE("accessibility: a reader's shape changes the tree before it is compared") {
	Reading reading([](AccessibleNode& window) {
		std::erase_if(window.children, [](const AccessibleNode& child) { return child.role == "list"; });
	});
	CHECK(reading.read().changed.size() == 3);
	reading.screen.runAction("less", reading.window->root());
	const AccessibleChanges& changes = reading.read();
	CHECK(changes.removed.empty());
	CHECK(std::ranges::none_of(changes.changed, &AccessibleChanges::Changed::added));
	reading.reader.forget();
	CHECK(reading.read().changed.size() == 3);
}
