/// @file
/// @brief The "anchors" and "fill" keys a node's layout reads: the edges written as text, each with an optional offset,
/// and what each wrong one is refused with, naming its place.

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <string>
#include <string_view>

using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

TEST_CASE("properties anchors: edges written as text place a node, and wrong ones are refused with their place") {
	ManualClock clock;
	const auto window = createHeadlessWindow(400, 300, clock);
	auto screen = affresco::Screen::fromString(R"json({
		"format": "affrescoui-screen", "version": 2,
		"root": { "id": "root", "children": [
			{ "id": "bar", "anchors": "left right:12 top", "height": 40 },
			{ "id": "body", "fill": 8 }
		] }
	})json");
	screen.build(*window);
	window->render();
	clock.advance(1.0);
	window->render();
	const affresco::Panel* bar = screen.find("bar");
	const affresco::Panel* body = screen.find("body");
	REQUIRE(bar);
	REQUIRE(body);
	CHECK(bar->frame().right == doctest::Approx(388.0f));
	CHECK(body->frame().left == doctest::Approx(8.0f));
	CHECK(body->frame().bottom == doctest::Approx(292.0f));

	const auto refuses = [&](std::string_view revision, std::string_view expected) {
		std::string error;
		CHECK_FALSE(screen.applyRevision(revision, &error));
		INFO(error);
		CHECK(error.find(expected) != std::string::npos);
	};
	refuses(R"({"set": {"#bar/anchors": "  "}})", R"(anchors: expected edges, e.g. "left right:12", or an object)");
	refuses(R"({"set": {"#bar/anchors": "left middle"}})",
	        "anchors: unknown edge 'middle' (expected top, bottom, left or right)");
	refuses(R"({"set": {"#bar/anchors": "left:wide"}})", "anchors.left:wide");
	refuses(R"({"set": {"#bar/anchors": "middle:4"}})", "anchors: unknown edge 'middle'");
	refuses(R"({"set": {"#body/fill": "wide"}})", "fill");
}
