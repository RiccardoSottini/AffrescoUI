/// @file
/// @brief What a gradient, a label's runs and an editor's view refuse, each with its place and the same words: the
/// messages of the functions split to read more simply, kept as they were.

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <string>
#include <string_view>

using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// @brief A panel with a gradient, a label with runs and an editor, each read as the document gives it.
constexpr const char* kScreen = R"json({
	"format": "affrescoui-screen", "version": 2,
	"root": { "id": "root", "children": [
		{ "id": "banner", "width": 400, "height": 40, "gradient": { "kind": "linear", "angle": 90,
		  "stops": [{ "at": 0, "color": "#000" }, { "at": 1, "color": "#fff" }] } },
		{ "type": "label", "id": "rich", "width": 400, "height": 20,
		  "runs": ["a", { "text": "b", "color": "#f00", "underline": true }] },
		{ "type": "editor", "id": "code", "width": 400, "height": 200, "text": "f(a)",
		  "bracketStyle": "underline", "matchStyle": "outline", "minimap": true, "minimapStyle": "text",
		  "minimapViewport": "hover" }
	] }
})json";

} // namespace

TEST_CASE("properties messages: a split reader refuses as before, with the place and the same words") {
	ManualClock clock;
	const auto window = createHeadlessWindow(400, 300, clock);
	auto screen = affresco::Screen::fromString(kScreen);
	screen.build(*window);
	window->render();

	const auto refuses = [&](std::string_view revision, std::string_view expected) {
		std::string error;
		CHECK_FALSE(screen.applyRevision(revision, &error));
		INFO(revision);
		INFO(error);
		CHECK(error.find(expected) != std::string::npos);
	};
	SUBCASE("a gradient") {
		refuses(R"({"set": {"#banner/gradient": {"stops": ["#000"], "spin": 1}}})",
		        "gradient.spin: unknown property (expected kind, angle or stops)");
		refuses(R"({"set": {"#banner/gradient": {"kind": "conic", "stops": ["#000"]}}})",
		        R"(gradient.kind: expected "linear" or "radial")");
		refuses(R"({"set": {"#banner/gradient": {"stops": []}}})",
		        "gradient.stops: expected a list of colours or {at, color} stops");
		refuses(R"({"set": {"#banner/gradient": {"stops": [{"at": 0, "color": "#000", "width": 2}]}}})",
		        "gradient.stops[0].width: unknown property (expected at or color)");
		std::string many = "[";
		for(int stop = 0; stop < 33; ++stop) many += stop == 0 ? R"("#000")" : R"(, "#000")";
		refuses(R"({"set": {"#banner/gradient": )" + many + "]}}", "gradient: at most 32 stops");
	}
	SUBCASE("a label's runs") {
		refuses(R"({"set": {"#rich/runs": [{"text": "b", "color": "red"}]}})", "runs[0].color: expected a color");
		refuses(R"({"set": {"#rich/runs": [{"text": "b", "underline": 1}]}})", "runs[0].underline");
		refuses(R"({"set": {"#rich/runs": [{"text": "b", "strike": "yes"}]}})", "runs[0].strike");
		refuses(R"({"set": {"#rich/runs": [{"text": "b", "background": 2}]}})", "runs[0].background");
		refuses(R"({"set": {"#rich/runs": [{"text": "b", "shadow": true}]}})", "runs[0].shadow");
	}
	SUBCASE("an editor's view") {
		refuses(R"({"set": {"#code/bracketStyle": "box"}})", R"(bracketStyle: expected "fill" or "underline")");
		refuses(R"({"set": {"#code/matchStyle": "box"}})", R"(matchStyle: expected "fill" or "outline")");
		refuses(R"({"set": {"#code/minimapStyle": "dots"}})", R"(minimapStyle: expected "bars" or "text")");
		refuses(R"({"set": {"#code/minimapViewport": "never"}})", R"(minimapViewport: expected "always" or "hover")");
		refuses(R"({"set": {"#code/wrap": "yes"}})", "wrap");
		refuses(R"({"set": {"#code/scrollMarks": 1}})", "scrollMarks");
	}
}
