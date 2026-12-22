/// @file
/// The seams of drawing: Window::sketch() starts one drawing at a time and endSketch() ends it, Tool::Draw is declared
/// but not offered (and its bit fits the Toolbox's mask), `"pick": "sketch"` passes a check and reaches the window
/// when it runs, Screen::sketchFor() answers nothing without a drawing, and showing ink without one moves nothing.
/// The record a drawing will be kept as is fixed here, so that the packages that make it and read it agree.

#include "Headless.hpp"
#include "checker/Checker.hpp"
#include "draw/Places.hpp"
#include "draw/Sketches.hpp"
#include "window/Toolboxing.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/Sketch.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using affresco::Action;
using affresco::json;
using affresco::Mods;
using affresco::MouseButton;
using affresco::Tool;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// A screen with a button that starts a drawing from the person's press, and one that starts it from a timer.
constexpr const char* drawingScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"state": { "drawn": null, "cancelled": 0 },
	"actions": {
		"draw": [{ "pick": "sketch", "hint": "Draw where it goes", "into": "state.drawn",
		           "onDone": [{ "set": "state.drawn", "to": "{{result}}" }],
		           "onCancel": [{ "increment": "state.cancelled" }] }]
	},
	"root": { "id": "root", "children": [{ "type": "column", "id": "main", "width": 200, "height": 300, "children": [
		{ "type": "label", "id": "draw", "text": "Draw", "width": 120, "height": 24, "onClick": [{ "run": "draw" }] },
		{ "type": "label", "id": "drawLater", "text": "Later", "width": 120, "height": 24,
		  "onClick": [{ "after": 10, "do": [{ "run": "draw" }] }] }
	] }] }
})json";

/// The record a drawing is kept as (at most format::maxSketchRecordBytes): the window's size, the marks the strokes
/// were read as, each with where it lands in the tree ("places") or what it points at; "ink" is the strokes as an
/// SVG path, kept by the engine only and never written into the state or sent with a request.
constexpr const char* sketchRecord = R"json({
	"id": "pick-3", "kind": "sketch", "revision": 12, "window": [960, 640],
	"marks": [
		{ "shape": "box", "bounds": [40, 420, 220, 90],
		  "places": [
			{ "relation": "between", "axis": "column", "index": 2, "of": 5,
			  "container": { "node": "#form", "type": "column",
			                 "source": { "address": "/program/form.lisp/form-view", "line": 7 } },
			  "after": "#name", "before": "#email" },
			{ "relation": "anchor", "edges": "bottom left", "offset": [40, 130], "size": [220, 90],
			  "container": { "node": "#page", "type": "column" } } ] },
		{ "shape": "arrow", "from": { "node": "#total", "type": "label" }, "to": { "mark": 0 } },
		{ "shape": "cross", "bounds": [600, 80, 40, 40], "parts": [{ "node": "#banner", "type": "row" }] },
		{ "shape": "ink", "bounds": [700, 300, 120, 40], "near": "#chart" } ],
	"words": false,
	"ink": "M40 420L260 420L260 510L40 510Z"
})json";

/// A screen in a headless window, with the errors its handlers report.
struct Drawing {
	ManualClock clock;                                                                ///< The window's time.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock); ///< Outlives the screen.
	affresco::Screen screen = affresco::Screen::fromString(drawingScreen);            ///< The screen.
	std::vector<std::string> errors;                                                  ///< What onError reported.

	Drawing() {
		static_cast<void>(screen.onError([this](const std::string& message) { errors.push_back(message); }));
		screen.build(*window);
		settle();
	}

	/// Lets what an event deferred happen, timers included.
	void settle() {
		for(int i = 0; i < 3; ++i) {
			clock.advance(20.0);
			window->runDeferredTasks();
			window->render();
		}
	}

	/// Clicks a panel's middle, the person's own press.
	/// @param id The panel's id.
	void click(const std::string& id) {
		const affresco::Rect frame = screen.get(id).screenBounds();
		const affresco::Vec2 at{(frame.left + frame.right) / 2.0f, (frame.top + frame.bottom) / 2.0f};
		window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, at});
		window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, at});
		settle();
	}

	/// Whether the last error reported says something.
	/// @param text What it should contain.
	/// @return true if there is one and it does.
	[[nodiscard]] bool lastSays(const std::string& text) const {
		return !errors.empty() && errors.back().contains(text);
	}
};

} // namespace

TEST_CASE("sketch seams: sketch() starts one drawing at a time, and endSketch() ends it with no callback") {
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock);
	int called = 0;
	affresco::SketchOptions options;
	options.hint = "Draw where it goes";
	const std::uint64_t id =
	    window->sketch(std::move(options), [&called](const std::optional<affresco::Sketch>&) { ++called; });
	CHECK(id != 0);
	CHECK(window->sketching());
	CHECK(window->tool() == Tool::Use);
	const auto count = [&called](const std::optional<affresco::Sketch>&) { ++called; };
	CHECK(window->sketch({}, count) == 0);
	CHECK(window->pick({}, [](affresco::Panel*) {}) == 0); // one mode at a time
	window->endSketch(0);                                  // no drawing of that id: nothing happens
	window->endSketch(id + 1);
	CHECK(window->sketching());
	window->endSketch(id);
	window->runDeferredTasks();
	window->render();
	CHECK(called == 0);
	CHECK_FALSE(window->sketching());
	// The pick starts: an ended drawing leaves nothing behind
	CHECK(window->pick({}, [](affresco::Panel*) {}) != 0);
	CHECK(window->picking());
}

TEST_CASE("sketch seams: Tool::Draw is declared but not offered, after Layers, on D, and its bit fits the mask") {
	namespace toolbox = affresco::detail;
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock);
	CHECK_FALSE(window->toolOffered(Tool::Draw));
	window->setTool(Tool::Draw);
	CHECK(window->tool() == Tool::Use);

	// By its index: the array's iterator is a pointer in one standard library and a class in another
	const std::ptrdiff_t at =
	    std::ranges::find(toolbox::toolKinds, Tool::Draw, &toolbox::ToolKind::tool) - toolbox::toolKinds.begin();
	REQUIRE(at < std::ssize(toolbox::toolKinds));
	CHECK(at == std::to_underlying(Tool::Layers) + 1);
	const toolbox::ToolKind& draw = toolbox::toolKinds[static_cast<std::size_t>(at)];
	CHECK(draw.key == affresco::Key::D);
	CHECK_FALSE(draw.offered);
	CHECK(toolbox::toolBit(Tool::Draw) != 0);
	CHECK((toolbox::hiddenByDefault() & toolbox::toolBit(Tool::Draw)) != 0);
}

TEST_CASE("sketch seams: \"pick\": \"sketch\" passes a check, and reaches the window when it runs") {
	const json document = json::parse(drawingScreen);
	const auto found = affresco::format::check(document, document["state"], {});
	REQUIRE(found.has_value());
	// NOLINTNEXTLINE(bugprone-unchecked-optional-access): REQUIRE above checked it
	const std::vector<affresco::format::Finding>& findings = found.value();
	for(const affresco::format::Finding& finding : findings) INFO(finding.text());
	CHECK(findings.empty());

	Drawing drawing;
	drawing.click("draw");
	CHECK((drawing.window->sketching() || drawing.lastSays("a pick or a drawing is already in progress")));
	const json state = json::parse(drawing.screen.stateJson());
	CHECK(state["drawn"].is_null());
	CHECK(state["cancelled"] == 0);
	if(drawing.window->sketching()) { // Escape ends it, so the next click reaches the screen
		drawing.window->routeKey({affresco::Key::Escape, 0, Action::Press, Mods{}});
		drawing.window->routeKey({affresco::Key::Escape, 0, Action::Release, Mods{}});
		drawing.settle();
	}

	// From a timer, it is refused as a pick is, before it is a drawing
	drawing.errors.clear();
	drawing.click("drawLater");
	CHECK(drawing.lastSays("a pick starts from the person's own input"));
}

TEST_CASE("sketch seams: keepPick keeps a part, and sketchFor answers nothing without a drawing") {
	Drawing drawing;
	CHECK(drawing.screen.keepPick(drawing.screen.get("draw")) == std::optional<std::string>("pick-1"));
	CHECK_FALSE(drawing.screen.sketchFor(0).has_value());
	CHECK_FALSE(drawing.screen.sketchFor(1).has_value());
}

TEST_CASE("sketch seams: ink shown without a drawing changes nothing") {
	Drawing drawing;
	const affresco::Rect before = drawing.screen.get("draw").screenBounds();
	drawing.window->showInk("M0 0L10 10", affresco::Color::hex(0xf59e0b));
	drawing.settle();
	CHECK_FALSE(drawing.window->sketching());
	CHECK(drawing.screen.get("draw").screenBounds() == before);
	drawing.window->hideInk();
	drawing.window->hideInk(); // twice: still nothing
	drawing.settle();
	CHECK(drawing.errors.empty());
}

TEST_CASE("sketch seams: the record of a drawing, and the copy that leaves the engine without its ink") {
	const json record = json::parse(sketchRecord);
	CHECK(record.dump().size() <= affresco::format::maxSketchRecordBytes);
	CHECK(record["kind"] == "sketch");
	CHECK(record["marks"].size() <= affresco::maxSketchMarks);
	for(const json& mark : record["marks"]) {
		CHECK(mark.contains("shape"));
		CHECK(mark.value("places", json::array()).size() <= affresco::format::maxPlacesPerMark);
		CHECK(mark.value("parts", json::array()).size() <= affresco::format::maxPartsPerMark);
	}
	CHECK(record["ink"].get<std::string>().size() <= affresco::maxInkBytes);

	const json shared = affresco::format::withoutInk(record);
	CHECK_FALSE(shared.contains("ink"));
	json expected = record;
	expected.erase("ink");
	CHECK(shared == expected);
	CHECK(affresco::format::withoutInk(shared) == shared);
}
