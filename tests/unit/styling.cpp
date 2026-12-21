/// @file
/// A node's `backdrop` and `elevation` and its drag's `momentum` and `spring` as values of the document: read,
/// clamped where they are applied, in states and bindings, in Lisp, and the checker's findings.

#include "Checker.hpp"
#include "Headless.hpp"
#include "Styling.hpp"

#include <affresco/affresco.hpp>
#include <affresco/lisp/Document.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::format::Finding;

namespace {

/// A screen built in a headless window.
struct Built {
	ManualClock clock;                        ///< The window's time.
	std::unique_ptr<affresco::Window> window; ///< The window.
	affresco::Screen screen;                  ///< The screen.
	/// Builds a screen.
	/// @param text The screen.
	explicit Built(std::string_view text)
	    : window(createHeadlessWindow(400, 400, clock)), screen(affresco::Screen::fromString(text)) {
		screen.build(*window);
		window->render();
	}
	/// A panel of the screen, which must exist.
	/// @param id Its id.
	/// @return It.
	[[nodiscard]] affresco::Panel& panel(const std::string& id) {
		affresco::Panel* found = screen.find(id);
		REQUIRE(found);
		return *found;
	}
	/// The backdrop of a panel, which must have one.
	/// @param id Its id.
	/// @return Its backdrop.
	[[nodiscard]] affresco::Backdrop backdrop(const std::string& id) {
		const affresco::Backdrop* found = panel(id).backdrop();
		REQUIRE(found != nullptr);
		return found != nullptr ? *found : affresco::Backdrop{};
	}
};

/// A screen whose root holds one part, "part".
/// @param part The part's keys after its id, as JSON text (e.g. `"elevation": 8`).
/// @param sections Other sections, as JSON text ending in a comma, or "".
/// @return The screen, as JSON text.
std::string withPart(std::string_view part, std::string_view sections = "") {
	return R"({"format": "affrescoui-screen", "version": 2, )" + std::string(sections) +
	       R"( "root": {"id": "root", "type": "column", "children": [
		{"id": "part", "width": 40, "height": 40, )" +
	       std::string(part) + "}]}}";
}

/// The error building a screen gives.
/// @param text The screen.
/// @return Its message, or "" if it builds.
std::string errorOf(std::string_view text) {
	try {
		const Built built(text);
	} catch(const std::exception& error) {
		return error.what();
	}
	return "";
}

/// The checker's findings on a document, one line each.
/// @param text The document, as JSON text.
/// @return The findings.
std::vector<std::string> findings(std::string_view text) {
	const json document = json::parse(text);
	const auto found = affresco::format::check(document, document.value("state", json::object()));
	REQUIRE(found);
	std::vector<std::string> result;
	if(!found) return result; // never: REQUIRE has stopped the test
	for(const Finding& finding : *found) result.push_back(finding.text());
	return result;
}

/// Whether one of the lines holds a text.
/// @param lines The lines.
/// @param text The text.
/// @return true if one does.
bool anyHas(const std::vector<std::string>& lines, std::string_view text) {
	return std::ranges::any_of(lines, [text](const std::string& line) { return line.contains(text); });
}

} // namespace

TEST_CASE("styling: a backdrop is read, clamped, and none when it changes nothing") {
	SUBCASE("blur and saturation") {
		Built built(withPart(R"("color": "#1e293bcc", "backdrop": {"blur": 20, "saturation": 1.4})"));
		CHECK(built.backdrop("part").blur == doctest::Approx(20.0));
		CHECK(built.backdrop("part").saturation == doctest::Approx(1.4));
	}
	SUBCASE("saturation left out keeps what is behind") {
		Built built(withPart(R"("backdrop": {"blur": 8})"));
		CHECK(built.backdrop("part").saturation == doctest::Approx(1.0));
	}
	SUBCASE("null, or one that changes nothing: none") {
		CHECK(Built(withPart(R"("backdrop": null)")).panel("part").backdrop() == nullptr);
		CHECK(Built(withPart(R"("backdrop": {"blur": 0})")).panel("part").backdrop() == nullptr);
		CHECK(Built(withPart(R"("color": "#ff0000")")).panel("part").backdrop() == nullptr);
	}
	SUBCASE("a bound value out of range is clamped where it is applied") {
		Built built(withPart(R"("backdrop": {"blur": "{{state.big}}", "saturation": "{{state.low}}"})",
		                     R"("state": {"big": 1e30, "low": -5},)"));
		CHECK(built.backdrop("part").blur == doctest::Approx(affresco::backdropLimits::maxBlur));
		CHECK(built.backdrop("part").saturation == doctest::Approx(0.0));
	}
	SUBCASE("a malformed backdrop is an error naming its place; a number out of range, the checker's finding") {
		CHECK(errorOf(withPart(R"("backdrop": 3)")).contains("backdrop"));
		CHECK(errorOf(withPart(R"("backdrop": {"blur": "far"})")).contains("backdrop.blur"));
		CHECK(anyHas(findings(withPart(R"("backdrop": {"blur": 80})")), "backdrop.blur: expected a number, 0 to 48"));
		CHECK(Built(withPart(R"("backdrop": {"blur": 80})")).backdrop("part").blur ==
		      doctest::Approx(affresco::backdropLimits::maxBlur)); // clamped where it is applied
		CHECK(errorOf(withPart(R"("backdrop": {"tint": "#fff"})")).contains("unknown key"));
	}
	SUBCASE("a state's backdrop, and window.reducedTransparency") {
		Built built(withPart(R"("backdrop": {"blur": 8}, "hover": {"backdrop": {"blur": 30}}, "type": "label",
			"text": "{{window.reducedTransparency ? 'opaque' : 'clear'}}")"));
		CHECK(built.backdrop("part").blur == doctest::Approx(8.0));
		const auto text = [&] { return dynamic_cast<affresco::Label&>(built.panel("part")).text(); };
		CHECK(text() == "clear");
		built.window->routeDisplay({.reducedTransparency = true});
		built.window->render();
		CHECK(text() == "opaque");
	}
}

TEST_CASE("styling: elevation casts a soft shadow straight down, and the node's own shadow wins") {
	SUBCASE("half of it down, one and a half times it soft") {
		Built built(withPart(R"("elevation": 8)"));
		const affresco::Shadow& shadow = built.panel("part").shadow();
		CHECK(shadow.isVisible());
		CHECK(shadow.offset.x == doctest::Approx(0.0));
		CHECK(shadow.offset.y == doctest::Approx(4.0));
		CHECK(shadow.blur == doctest::Approx(12.0));
	}
	SUBCASE("a node's own shadow wins") {
		Built built(withPart(R"("elevation": 8, "shadow": {"y": 2, "blur": 3, "color": "#00000080"})"));
		CHECK(built.panel("part").shadow().blur == doctest::Approx(3.0));
	}
	SUBCASE("0, or none: no shadow") {
		CHECK_FALSE(Built(withPart(R"("elevation": 0)")).panel("part").shadow().isVisible());
		CHECK_FALSE(Built(withPart(R"("color": "#ffffff")")).panel("part").shadow().isVisible());
	}
	SUBCASE("a state raises it") {
		Built built(withPart(R"("elevation": 2, "hover": {"elevation": 16})"));
		CHECK(built.panel("part").shadow().blur == doctest::Approx(3.0));
	}
	SUBCASE("out of range is clamped; NaN and infinities have no shadow") {
		CHECK(affresco::format::elevationShadow(1000.0f).blur ==
		      doctest::Approx(affresco::format::maxElevation * 1.5f));
		for(const float elevation : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
		                             -std::numeric_limits<float>::infinity(), -3.0f}) {
			CAPTURE(elevation);
			CHECK_FALSE(affresco::format::elevationShadow(elevation).isVisible());
		}
		CHECK(errorOf(withPart(R"("elevation": "high")")).contains("elevation"));
	}
}

TEST_CASE("styling: a drag's momentum and spring reach the panel") {
	SUBCASE("momentum alone: the smooth spring") {
		Built built(withPart(R"("drag": {"data": 1, "momentum": true})"));
		const affresco::Momentum* momentum = built.panel("part").momentum();
		REQUIRE(momentum != nullptr);
		CHECK(momentum->spring == affresco::DragSpring::Smooth);
	}
	SUBCASE("each spring by its name") {
		for(const affresco::format::NamedSpring& named : affresco::format::namedSprings()) {
			CAPTURE(named.name);
			Built built(withPart(std::string(R"("drag": {"momentum": true, "spring": ")") + std::string(named.name) +
			                     "\"}"));
			const affresco::Momentum* momentum = built.panel("part").momentum();
			REQUIRE(momentum != nullptr);
			CHECK(momentum->spring == named.spring);
		}
	}
	SUBCASE("no momentum: none, and the drag drags as it always has") {
		CHECK(Built(withPart(R"("drag": {"data": 1})")).panel("part").momentum() == nullptr);
		CHECK(Built(withPart(R"("drag": {"momentum": false})")).panel("part").momentum() == nullptr);
		CHECK(Built(withPart(R"("color": "#ffffff")")).panel("part").momentum() == nullptr);
	}
	SUBCASE("a spring without momentum, or one with no such name, is an error") {
		CHECK(errorOf(withPart(R"("drag": {"spring": "gentle"})")).contains("needs \"momentum\": true"));
		CHECK(errorOf(withPart(R"("drag": {"momentum": true, "spring": "heavy"})")).contains("drag.spring"));
		CHECK(errorOf(withPart(R"("drag": {"momentum": "yes"})")).contains("drag.momentum"));
	}
	SUBCASE("its moves follow its spring") {
		Built built(withPart(R"("drag": {"momentum": true, "spring": "bouncy"}, "morph": {"ms": 200})"));
		CHECK(built.panel("part").morphTiming().ms == 200); // the node's own timing stays; the spring comes from it
		REQUIRE(built.panel("part").momentum() != nullptr);
	}
	SUBCASE("springNamed() knows the four names, and nothing else") {
		CHECK(affresco::format::springNamed("gentle") == affresco::DragSpring::Gentle);
		CHECK_FALSE(affresco::format::springNamed("Gentle"));
		CHECK_FALSE(affresco::format::springNamed(""));
		CHECK(affresco::format::namedSprings().front().name == "smooth");
	}
}

TEST_CASE("styling: Lisp writes them as keywords of the form") {
	const json document = affresco::lisp::buildDocument(affresco::lisp::readDocument(R"((ns kitchen.index)
(defscreen main
  (column
    (node#bar :backdrop {:blur 20} :color "#ffffffcc" :elevation 4)
    (node#tile :drag {:data 1 :momentum true :spring gentle})))
)",
	                                                                                 "index.screen.lisp"));
	Built built(document.dump());
	CHECK(built.backdrop("bar").blur == doctest::Approx(20.0));
	CHECK(built.panel("bar").shadow().offset.y == doctest::Approx(2.0));
	const affresco::Momentum* momentum = built.panel("tile").momentum();
	REQUIRE(momentum != nullptr);
	CHECK(momentum->spring == affresco::DragSpring::Gentle);
}

TEST_CASE("styling: the checker finds values out of range, unknown springs and text too faint on a translucent part") {
	SUBCASE("sound styling: nothing") {
		CHECK(findings(withPart(R"("backdrop": {"blur": 20}, "color": "#ffffffcc", "elevation": 8)")).empty());
		CHECK(findings(withPart(R"("drag": {"data": 1, "momentum": true, "spring": "snappy"})")).empty());
		CHECK(findings(withPart(R"("hover": {"elevation": 12, "backdrop": {"blur": 4}})")).empty());
	}
	SUBCASE("values out of range, or of the wrong shape") {
		CHECK(anyHas(findings(withPart(R"("backdrop": {"blur": 500})")), "backdrop.blur"));
		CHECK(anyHas(findings(withPart(R"("backdrop": {"frost": 1})")), "unknown key"));
		CHECK(anyHas(findings(withPart(R"("backdrop": "glass")")), "expected {\"blur\""));
		CHECK(anyHas(findings(withPart(R"("elevation": 99)")), "0 to 24"));
		CHECK(anyHas(findings(withPart(R"("hover": {"elevation": -1})")), "hover.elevation"));
	}
	SUBCASE("a spring with no such name, or without momentum") {
		CHECK(anyHas(findings(withPart(R"("drag": {"momentum": true, "spring": "heavy"})")), "drag.spring"));
		CHECK(anyHas(findings(withPart(R"("drag": {"spring": "gentle"})")), "needs \"momentum\": true"));
	}
	SUBCASE("text under 4.5:1 on a translucent part's colour") {
		const std::string faint =
		    withPart(R"("backdrop": {"blur": 20}, "color": "#ffffff80", "type": "label", "text": "Hi",
		        "textColor": "#bbbbbb")");
		CHECK(anyHas(findings(faint), "contrast on its translucent part"));
		const std::string strong =
		    withPart(R"("backdrop": {"blur": 20}, "color": "#ffffffee", "type": "label", "text": "Hi",
		        "textColor": "#111111")");
		CHECK_FALSE(anyHas(findings(strong), "contrast"));
	}
	SUBCASE("contrast is the worse of a black and a white backdrop") {
		const affresco::Color white = affresco::colors::white;
		const affresco::Color black = affresco::colors::black;
		const affresco::Color halfWhite = white.withAlpha(0.5f);
		CHECK(affresco::format::contrastRatio(black, white, black) == doctest::Approx(21.0).epsilon(0.01));
		CHECK(affresco::format::contrastRatio(black, halfWhite, black) <
		      affresco::format::contrastRatio(black, halfWhite, white));
	}
}
