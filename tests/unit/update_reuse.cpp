/// @file
/// Panels kept for another node: a page that `when` swaps in, built into the panels of the page it replaced, starts
/// as a new one would (unscrolled), while a panel that shows the same node again keeps where the person scrolled it.

#include "Headless.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

using affresco::Vec2;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// Two pages in one place, one shown at a time, each a scrolling column of its own taller than the window.
constexpr const char* pages = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"state": { "page": "a", "count": 0 },
	"actions": {
		"a": [{ "set": "state.page", "to": "a" }],
		"b": [{ "set": "state.page", "to": "b" }],
		"count": [{ "increment": "state.count" }]
	},
	"root": { "type": "panel", "children": [
		{ "id": "pageA", "when": "{{state.page == 'a'}}", "fill": true, "children": [
			{ "type": "column", "id": "scrollA", "fill": true, "scroll": "vertical", "children": [
				{ "type": "label", "id": "countA", "text": "{{state.count}}", "height": 400 },
				{ "type": "panel", "height": 400 }] }] },
		{ "id": "pageB", "when": "{{state.page == 'b'}}", "fill": true, "children": [
			{ "type": "column", "id": "scrollB", "fill": true, "scroll": "vertical", "children": [
				{ "type": "panel", "height": 400 },
				{ "type": "panel", "height": 400 }] }] }
	] }
})json";

} // namespace

TEST_CASE("updates: a page `when` swaps in starts unscrolled, though it takes the panels of the page it replaced") {
	const ManualClock clock;
	const auto window = createHeadlessWindow(200, 200, clock);
	affresco::Screen screen = affresco::Screen::fromString(pages);
	screen.build(*window);
	window->render();
	window->routeScroll({{0.0f, -4.0f}, {100.0f, 100.0f}});
	affresco::Panel* scrolled = window->root().findById("scrollA");
	REQUIRE(scrolled != nullptr);
	CHECK(scrolled->scrollOffset().y > 0.0f);

	screen.runAction("count", window->root()); // the same nodes again: the scroll stays
	window->render();
	CHECK(window->root().findById("scrollA")->scrollOffset().y > 0.0f);

	screen.runAction("b", window->root()); // a regression: page b opened scrolled as far as page a had been
	window->render();
	const affresco::Panel* other = window->root().findById("scrollB");
	REQUIRE(other != nullptr);
	CHECK(other->scrollOffset() == Vec2{});
}
