/// @file
/// A portal follows its own part through revisions that move it and then wrap it: the panel it followed may be reused
/// for another part, and the portal finds its own part again instead of showing the other one.

#include "Headless.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// A header and two lists side by side, each list a column with a label naming it.
constexpr const char* listsScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"root": { "id": "root", "children": [ { "id": "page", "type": "column", "fill": true, "gap": 6, "children": [
		{ "id": "header", "type": "row", "height": 28, "gap": 6, "children": [
			{ "id": "counter", "type": "label", "width": 120, "text": "Count" }
		] },
		{ "id": "lists", "type": "row", "gap": 8, "height": 160, "children": [
			{ "id": "todo", "type": "column", "width": 140, "children": [
				{ "type": "label", "height": 22, "width": 120, "text": "To do" }
			] },
			{ "id": "done", "type": "column", "width": 140, "children": [
				{ "type": "label", "height": 22, "width": 120, "text": "Done" }
			] }
		] }
	] } ] }
})json";

/// The ids and label texts of a window's panels, one a line, in the order of the tree.
/// @param panel The subtree's top.
/// @param out The description so far.
void describe(const affresco::Panel& panel, std::string& out) {
	out += "#" + panel.id();
	if(const auto* label = dynamic_cast<const affresco::Label*>(&panel)) out += " \"" + label->text() + "\"";
	out += '\n';
	for(const auto& child : panel.children()) describe(*child, out);
}

/// What a window shows, laid out: its panels' ids and texts.
/// @param window The window.
/// @return The description.
std::string shownIn(affresco::Window& window) {
	window.runDeferredTasks();
	static_cast<void>(window.panelAt({}));
	std::string out;
	describe(window.root(), out);
	return out;
}

} // namespace

TEST_CASE("portals: a part moved and then wrapped is followed, not the part that takes its old panel") {
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(480, 360, clock);
	const std::unique_ptr<affresco::Window> other = createHeadlessWindow(200, 120, clock);
	const std::unique_ptr<affresco::Window> fresh = createHeadlessWindow(200, 120, clock);
	affresco::Screen screen = affresco::Screen::fromString(listsScreen);
	std::vector<std::string> errors;
	static_cast<void>(screen.onError([&errors](const std::string& message) { errors.push_back(message); }));
	screen.build(*window);
	window->runDeferredTasks();

	const std::optional<affresco::format::PortalId> id =
	    screen.openPortal({"#todo", nullptr, {200.0f, 120.0f}}, *other);
	INFO(screen.portalError());
	REQUIRE(id);

	const auto revise = [&](std::string_view revision) {
		std::string error;
		CHECK_MESSAGE(screen.applyRevision(revision, &error), error);
		window->runDeferredTasks();
		window->render();
	};
	revise(R"({"author": "user", "message": "Move", "move": {"#todo": "#header/children/0"}})");
	revise(R"({"author": "user", "message": "Wrap", "patch": [
		{"op": "add", "path": "/root/children/0/children/0/children/0",
		 "value": {"type": "column", "id": "todoWrap", "children": []}},
		{"op": "move", "from": "/root/children/0/children/0/children/1",
		 "path": "/root/children/0/children/0/children/0/children/0"}]})");

	const std::string shown = shownIn(*other);
	CHECK(shown.contains("#todo\n"));
	CHECK(shown.contains("\"To do\""));
	CHECK_FALSE(shown.contains("#done"));

	// What it shows is what a portal opened now on the same part shows
	const std::optional<affresco::format::PortalId> again =
	    screen.openPortal({"#todo", nullptr, {200.0f, 120.0f}}, *fresh);
	REQUIRE(again);
	CHECK(shownIn(*fresh) == shown);
	screen.closePortal(again.value_or(0));
	screen.closePortal(id.value_or(0));
	CHECK(errors.empty());
}
