/// @file
/// Touch in a screen document, played by scenarios (automation's tap, longPress, swipe, pinch and device steps): the
/// handlers a finger runs, drag and drop after a rest, a canvas zoomed by two fingers, and what `window.pointer`,
/// `window.device` and `window.safeArea` say. Headless: no display and no OpenGL.

#include "Headless.hpp"
#include "HistoryFiles.hpp" // TemporaryFolder

#include <affresco/affresco.hpp>
#include <affresco/automation/Scenarios.hpp>

#include <doctest/doctest.h>

#include <fstream>
#include <string>
#include <string_view>

namespace automation = affresco::automation;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// A button, a list of cards that scrolls and drops on a bin, a canvas and what the window says of its device.
constexpr std::string_view touchScreen = R"json({
	"format": "affrescoui-screen", "version": 2,
	"window": { "width": 400, "height": 300 },
	"state": { "clicks": 0, "doubles": 0, "menus": 0, "scrolls": 0, "dropped": "", "board": { "camera": { "x": 0, "y": 0, "zoom": 1 } }, "level": 0 },
	"root": { "id": "root", "children": [
		{ "type": "panel", "id": "button", "anchors": { "left": 0, "top": 0 }, "width": 60, "height": 20, "cursor": "hand",
		  "onClick": [{ "increment": "state.clicks" }], "onDoubleClick": [{ "increment": "state.doubles" }],
		  "onContextMenu": [{ "increment": "state.menus" }] },
		{ "type": "panel", "id": "list", "anchors": { "left": 0, "top": 60 }, "width": 150, "height": 100, "scroll": "vertical",
		  "onScroll": [{ "increment": "state.scrolls" }], "children": [
			{ "type": "stack", "id": "cards", "width": 150, "height": 400, "children": [
				{ "type": "panel", "id": "card", "repeat": { "for": "card", "in": [1, 2, 3, 4, 5, 6, 7, 8] },
				  "width": 150, "height": 50, "drag": { "data": "{{card}}" } }
			] }
		] },
		{ "type": "panel", "id": "bin", "anchors": { "left": 200, "top": 60 }, "width": 60, "height": 60,
		  "onDrop": [{ "set": "state.dropped", "to": "{{event.data}}" }] },
		{ "type": "slider", "id": "level", "bind": "state.level", "anchors": { "left": 200, "top": 10 }, "width": 150,
		  "height": 20, "min": 0, "max": 100 },
		{ "type": "canvas", "id": "board", "bind": "state.board", "anchors": { "left": 200, "top": 160 }, "width": 180, "height": 120, "children": [
			{ "type": "panel", "id": "shape", "anchors": { "left": 10, "top": 10 }, "width": 40, "height": 40 }
		] },
		{ "type": "label", "id": "said", "text": "{{window.pointer}} {{window.device}} {{window.safeArea.bottom}}",
		  "anchors": { "left": 0, "top": 200 }, "width": 150, "height": 20 },
		{ "type": "label", "id": "zoomed", "text": "{{round(state.board.camera.zoom * 100)}} {{state.level > 30}}",
		  "anchors": { "left": 0, "top": 250 }, "width": 150, "height": 20 },
		{ "type": "panel", "id": "narrow", "visible": "{{window.device == 'phone'}}", "anchors": { "left": 0, "top": 230 },
		  "width": 20, "height": 20 }
	] }
})json";

/// Plays steps on the screen, and gives what failed.
/// @param steps The steps, as JSON text.
/// @return Every failure, "" for none.
std::string failuresOf(std::string_view steps) {
	const affresco::test::TemporaryFolder folder;
	std::ofstream(folder.path() / "touch.screen.json") << touchScreen;
	automation::Options options;
	options.pictures = false; // headless
	const automation::Report report = automation::run(
	    automation::ScenarioFile::parse(
	        R"({"version": 2, "screen": "touch.screen.json", "scenarios": [{"name": "touch", "steps": )" +
	            std::string(steps) + "}]}",
	        folder.path() / "touch.scenarios.json"),
	    options);
	std::string failures;
	for(const automation::ScenarioResult& scenario : report.scenarios)
		for(const automation::Failure& failure : scenario.failures)
			failures += std::to_string(failure.step) + ": " + failure.problem + "\n";
	return failures;
}

} // namespace

TEST_CASE("touch screens: taps click, two are a double click, and a long press opens the menu") {
	CHECK(failuresOf(R"([
		{ "tap": "#button" }, { "expect": { "state": "clicks", "is": 1 } },
		{ "wait": 100 }, { "tap": [31, 11] }, { "expect": { "state": "doubles", "is": 1 } },
		{ "wait": 1000 }, { "longPress": "#button" },
		{ "expect": { "state": "menus", "is": 1 } }, { "expect": { "state": "clicks", "is": 2 } },
		{ "wait": 1000 }, { "tap": [30, 29] }, { "expect": { "state": "clicks", "is": 3 } },
		{ "tap": [30, 40] }, { "expect": { "state": "clicks", "is": 3 } }
	])") == "");
}

TEST_CASE("touch screens: a draggable card scrolls its list, and is dragged once the finger has rested") {
	CHECK(failuresOf(R"([
		{ "swipe": [75, 140], "dy": -60, "hold": 100 },
		{ "expect": { "state": "dropped", "is": "" } },
		{ "expect": { "state": "scrolls", "is": 9 } },
		{ "wait": 0 },
		{ "swipe": [75, 75], "dx": 150, "dy": 10, "rest": 500 },
		{ "expect": { "state": "scrolls", "is": 9 } },
		{ "expect": { "state": "dropped", "is": 2 } }
	])") == "");
}

TEST_CASE("touch screens: a slider follows the finger, and two fingers zoom a canvas") {
	CHECK(failuresOf(R"([
		{ "swipe": [220, 20], "dx": 100 },
		{ "pinch": "#board", "factor": 2, "dx": 20 },
		{ "wait": 0 }, { "expect": { "node": "#zoomed", "text": "200 true" } },
		{ "pinch": "#board", "factor": 0.5 },
		{ "wait": 0 }, { "expect": { "node": "#zoomed", "text": "100 true" } }
	])") == "");
}

TEST_CASE("touch screens: the window says the pointer last used, the device and what it covers") {
	CHECK(failuresOf(R"([
		{ "wait": 0 }, { "expect": { "node": "#said", "text": "mouse desktop 0" } },
		{ "expect": { "node": "#narrow", "property": "visible", "is": false } },
		{ "tap": "#button" }, { "wait": 0 }, { "expect": { "node": "#said", "text": "touch desktop 0" } },
		{ "click": "#button" }, { "wait": 0 }, { "expect": { "node": "#said", "text": "mouse desktop 0" } },
		{ "device": { "pointer": "touch", "kind": "phone", "safeArea": { "top": 47, "bottom": 34 } } }, { "wait": 0 },
		{ "expect": { "node": "#said", "text": "touch phone 34" } },
		{ "expect": { "node": "#narrow", "property": "visible", "is": true } }
	])") == "");
}

TEST_CASE("touch screens: a screen knows it is seen in a page of a browser, once it is") {
	const ManualClock clock;
	const auto window = createHeadlessWindow(400, 300, clock);
	affresco::Screen screen = affresco::Screen::fromString(R"json({
		"format": "affrescoui-screen", "version": 2, "state": {},
		"root": { "id": "root", "children": [
			{ "type": "panel", "id": "folders", "when": "{{!window.browser}}", "width": 60, "height": 40 }] } })json");
	screen.build(*window);
	window->render();
	CHECK(screen.find("folders") != nullptr);
	int told = 0;
	window->onDevice.connect([&] { ++told; });
	window->setInBrowser(true);
	window->setInBrowser(true);
	window->render();
	CHECK(told == 1);
	CHECK(screen.find("folders") == nullptr);
}

TEST_CASE("touch screens: what a tap opens to be typed in shows the keyboard within the tap itself") {
	ManualClock clock;
	const auto window = createHeadlessWindow(400, 300, clock);
	affresco::Screen screen = affresco::Screen::fromString(R"json({
		"format": "affrescoui-screen", "version": 2, "state": { "open": false, "note": "", "editing": false },
		"root": { "id": "root", "children": [
			{ "type": "panel", "id": "add", "anchors": { "left": 0, "top": 0 }, "width": 60, "height": 40,
			  "onClick": [{ "set": "state.open", "to": true }] },
			{ "type": "panel", "id": "beside", "anchors": { "left": 100, "top": 0 }, "width": 60, "height": 40,
			  "onClick": [{ "set": "state.note", "to": "beside" }] },
			{ "type": "label", "id": "said", "visible": "{{!state.editing}}", "text": "words", "anchors": { "left": 200, "top": 0 },
			  "width": 100, "height": 40, "onClick": [{ "set": "state.editing", "to": true }] },
			{ "type": "editor", "id": "words", "when": "{{state.editing}}", "autofocus": true, "bind": "state.note",
			  "anchors": { "left": 200, "top": 0 }, "width": 100, "height": 40 },
			{ "type": "panel", "id": "box", "overlay": { "placement": "window", "open": "state.open", "modal": true },
			  "anchors": { "left": 50, "top": 100 }, "width": 300, "height": 100, "children": [
				{ "type": "textarea", "id": "title", "autofocus": true, "bind": "state.note",
				  "anchors": { "left": 10, "top": 10 }, "width": 200, "height": 30 }] }
		] } })json");
	screen.build(*window);
	window->render();
	const auto tap = [&](affresco::Vec2 at) {
		window->routeTouch({1, affresco::TouchPhase::Began, at, clock.seconds()});
		window->routeTouch({1, affresco::TouchPhase::Ended, at, clock.seconds()});
	};
	tap({130.0f, 20.0f});
	CHECK(window->onScreenKeyboard() == affresco::TextEntry::None);
	tap({250.0f, 20.0f}); // the text becomes its editor
	CHECK(window->onScreenKeyboard() == affresco::TextEntry::Lines);
	window->setFocus(nullptr);
	window->render();
	CHECK(window->onScreenKeyboard() == affresco::TextEntry::None);
	tap({30.0f, 20.0f}); // and no frame after it
	CHECK(window->onScreenKeyboard() == affresco::TextEntry::Line);
	window->routeChar({U'!'});
	window->render();
	CHECK(affresco::json::parse(screen.stateJson())["note"] == "beside!");
}

TEST_CASE("touch screens: a touch step that is wrong says where") {
	/// The error a step gives when its file is read.
	const auto errorOf = [](std::string_view step) -> std::string {
		try {
			static_cast<void>(automation::ScenarioFile::parse(
			    R"({"version": 2, "screen": "a.json", "scenarios": [{"name": "a", "steps": [)" + std::string(step) +
			        "]}]}",
			    "place.scenarios.json"));
		} catch(const affresco::DocumentError& error) {
			return error.what();
		}
		return "";
	};
	CHECK(errorOf(R"({"tap": "button"})").contains("steps[0].tap: expected [x, y]"));
	CHECK(errorOf(R"({"tap": "#a", "ms": 5})").contains("steps[0].ms: unknown key here"));
	CHECK(errorOf(R"({"swipe": "#a", "dx": 1e9})").contains("steps[0].dx: expected a number from -16384 to 16384"));
	CHECK(errorOf(R"({"swipe": "#a", "ms": 20000})").contains("steps[0].ms: expected a number from 0 to 10000"));
	CHECK(errorOf(R"({"pinch": "#a", "factor": 0})").contains("steps[0].factor: expected a number from 0.1"));
	CHECK(errorOf(R"({"device": {}})").contains("steps[0].device: expected"));
	CHECK(errorOf(R"({"device": {"kind": "watch"}})").contains("steps[0].device.kind: expected"));
	CHECK(errorOf(R"({"device": {"browser": 1}})").contains("browser: expected true or false"));
	CHECK(errorOf(R"({"device": {"safeArea": {"bottom": -1}}})").contains("safeArea.bottom: expected a number from 0"));
	CHECK(errorOf(R"({"longPress": {"role": "button"}, "nth": 1})").empty());
}
