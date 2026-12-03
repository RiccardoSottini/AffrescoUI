/// @file
/// @brief What a "tabs" node refuses, each with its place and the same words: tabs that aren't a list, a tab without
/// an id, an accent on an edge a strip hasn't, and a colour that isn't one.

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/Tabs.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <string>
#include <string_view>

using affresco::Tabs;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

TEST_CASE("types tabs: a strip's wrong keys are refused with their place, and the right ones still read") {
	ManualClock clock;
	const auto window = createHeadlessWindow(400, 100, clock);
	auto screen = affresco::Screen::fromString(R"json({
		"format": "affrescoui-screen", "version": 2,
		"root": { "id": "root", "children": [
			{ "type": "tabs", "id": "strip", "width": 400, "height": 32,
			  "tabs": ["a", { "id": "b", "label": "Bee", "italic": true }], "accentEdge": "top" }
		] }
	})json");
	screen.build(*window);
	window->render();
	const auto* tabs = dynamic_cast<const Tabs*>(screen.find("strip"));
	REQUIRE(tabs);
	REQUIRE(tabs->tabs().size() == 2);
	CHECK(tabs->tabs()[1].label == "Bee");
	CHECK(tabs->tabs()[1].italic);

	const auto refuses = [&](std::string_view revision, std::string_view expected) {
		std::string error;
		CHECK_FALSE(screen.applyRevision(revision, &error));
		INFO(error);
		CHECK(error.find(expected) != std::string::npos);
	};
	refuses(R"({"set": {"#strip/tabs": 3}})", "tabs: expected a list of tabs");
	refuses(R"({"set": {"#strip/tabs": ["a", {"label": "no id"}]}})", "tabs[1].id: a tab needs an id");
	refuses(R"({"set": {"#strip/tabs": [{"id": "a", "iconColor": "red"}]}})",
	        "tabs[0].iconColor: expected a hex colour: #rgb, #rrggbb or #rrggbbaa");
	refuses(R"({"set": {"#strip/accentEdge": "left"}})", R"(accentEdge: expected "top" or "bottom")");
	refuses(R"({"set": {"#strip/keepMarker": 1}})", "keepMarker");
	refuses(R"({"set": {"#strip/tabGap": "wide"}})", "tabGap");
	CHECK(tabs->tabs().size() == 2); // each refusal left the strip as it was
}
