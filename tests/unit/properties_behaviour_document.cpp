/// @file
/// @brief The behaviour keys a node reads after its look: those that hold a state path ("bind", "caret",
/// "viewport") are refused, with the same words, on a node that hasn't them, and so is a locked node without an id.

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <string>

using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// @brief The error building a screen of one node gives.
/// @param node The node, as JSON.
/// @return The error, or empty if it builds.
std::string buildError(const std::string& node) {
	ManualClock clock;
	const auto window = createHeadlessWindow(200, 100, clock);
	try {
		auto screen = affresco::Screen::fromString(
		    R"({"format": "affrescoui-screen", "version": 2, "state": {"x": "", "on": false}, "root": {"id": "root", "children": [)" +
		    node + "]}}");
		screen.build(*window);
	} catch(const affresco::DocumentError& error) {
		return error.what();
	}
	return {};
}

} // namespace

TEST_CASE(
    "properties behaviour: a state path on a node that hasn't one is refused, as is a locked node without an id") {
	CHECK(buildError(
	          R"({"type": "editor", "id": "e", "bind": "state.x", "caret": "state.c", "viewport": "state.v"})") == "");
	CHECK(buildError(R"({"type": "toggle", "id": "t", "bind": "state.on"})") == "");

	CHECK(buildError(R"({"type": "label", "id": "l", "text": "a", "bind": "state.x"})")
	          .find("only text areas, text editors and widgets with a value (toggles, checkboxes, sliders, splits, "
	                "tabs, trees, lists, tables) can \"bind\"") != std::string::npos);
	CHECK(buildError(R"({"type": "textarea", "id": "a", "caret": "state.c"})")
	          .find(R"(only text editors have "caret")") != std::string::npos);
	CHECK(buildError(R"({"type": "textarea", "id": "a", "viewport": "state.v"})")
	          .find(R"(only text editors have "viewport")") != std::string::npos);
	CHECK(buildError(R"({"type": "label", "text": "a", "locked": true})").find(R"(a locked node needs an "id")") !=
	      std::string::npos);
	CHECK(buildError(R"({"type": "label", "text": "a", "locked": false})") == "");
}
