/// @file
/// Materials as values of the document: the `materials` section and a node's `material` key, found in the document
/// and then in the kit, tuned with {"use", ...}, clamped where they are applied; the light's tokens and the shadow
/// of elevation; the weight and the spring; `defmaterial` in Lisp; and the checker's findings.

#include "Checker.hpp"
#include "Headless.hpp"
#include "Materials.hpp"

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
using affresco::MaterialKind;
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
	/// The material of a panel, which must have one.
	/// @param id Its id.
	/// @return Its look.
	[[nodiscard]] const affresco::MaterialLook& look(const std::string& id) {
		const affresco::MaterialLook* found = panel(id).material();
		REQUIRE(found);
		return *found;
	}
	/// The weight of a panel, which must have one.
	/// @param id Its id.
	/// @return Its weight.
	[[nodiscard]] const affresco::Weight& weight(const std::string& id) {
		const affresco::Weight* found = panel(id).weight();
		REQUIRE(found);
		return *found;
	}
};

/// A screen whose root holds one part, "part".
/// @param part The part's keys after its id, as JSON text (e.g. `"material": "glass"`).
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

/// The error checking a "materials" section gives, as a document's rules check it.
/// @param section The section, as JSON text.
/// @return Its message, or "" if it is well formed.
std::string sectionError(std::string_view section) {
	try {
		affresco::format::checkMaterialsSection(json::parse(section), "materials");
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

TEST_CASE("materials: a node's material is found in the document, then in the kit") {
	SUBCASE("the document's own") {
		Built built(withPart(R"("material": "slab")",
		                     R"("materials": {"slab": {"base": "paper", "elevation": 4, "mass": 2, "bounce": 0.3}},)"));
		CHECK(built.look("part").kind == MaterialKind::Paper);
		CHECK(built.look("part").elevation == doctest::Approx(4.0));
		CHECK(built.weight("part").mass == doctest::Approx(2.0));
		CHECK(built.weight("part").bounce == doctest::Approx(0.3));
		CHECK(built.weight("part").friction == // left out: the base's
		      doctest::Approx(affresco::format::baseMaterial(MaterialKind::Paper).weight.friction));
	}
	SUBCASE("the kit's") {
		Built built(withPart(R"("material": "glass")"));
		const affresco::MaterialLook& glass = built.look("part");
		CHECK(glass.kind == MaterialKind::Glass);
		CHECK(glass.blur == doctest::Approx(20.0));
		CHECK(glass.tint.a >= 0.7f); // glass stays readable
		CHECK(built.weight("part").mass == doctest::Approx(0.8));
	}
	SUBCASE("the document's wins over the kit's of the same name") {
		Built built(withPart(R"("material": "glass")", R"("materials": {"glass": {"base": "metal"}},)"));
		CHECK(built.look("part").kind == MaterialKind::Metal);
	}
	SUBCASE("every material of the kit is there, with what it is for") {
		const json& kit = affresco::componentLibrary()->materials();
		for(const char* name : {"glass", "frost", "paper", "card", "metal", "matte"}) {
			CAPTURE(name);
			REQUIRE(kit.contains(name));
			CHECK(kit[name]["about"].is_string());
			CHECK(Built(withPart(std::string(R"("material": ")") + name + "\"")).panel("part").material());
		}
	}
	SUBCASE("null: none") {
		Built built(withPart(R"("material": null)"));
		CHECK_FALSE(built.panel("part").material());
		CHECK_FALSE(built.panel("part").weight());
	}
	SUBCASE("bound to the state") {
		Built built(withPart(R"("material": "{{state.surface}}")", R"("state": {"surface": "metal"},)"));
		CHECK(built.look("part").kind == MaterialKind::Metal);
	}
	SUBCASE("an unknown name is an error") {
		CHECK(errorOf(withPart(R"("material": "nope")")).find("no material named 'nope'") != std::string::npos);
		CHECK(errorOf(withPart(R"("material": {"use": "nope"})")).find("material.use") != std::string::npos);
		CHECK(errorOf(withPart(R"("material": 3)")).find("material") != std::string::npos);
	}
}

TEST_CASE("materials: {\"use\", ...} tunes a material for one node") {
	Built built(withPart(R"("material": {"use": "glass", "blur": 4, "tint": "#ff000080", "mass": 3})"));
	const affresco::MaterialLook& look = built.look("part");
	CHECK(look.blur == doctest::Approx(4.0));
	CHECK(look.saturation == doctest::Approx(1.4)); // the rest: the kit's glass
	CHECK(look.tint.r == doctest::Approx(1.0));
	CHECK(look.tint.a == doctest::Approx(128.0 / 255.0));
	CHECK(built.weight("part").mass == doctest::Approx(3.0));
}

TEST_CASE("materials: the section's values are checked, and a tuning's are clamped") {
	SUBCASE("the section refuses what isn't a material") {
		CHECK(sectionError(R"({"slab": {"base": "wood"}})").find("materials.slab.base") != std::string::npos);
		CHECK(sectionError(R"({"slab": {"base": "glass", "blur": 500}})").find("blur") != std::string::npos);
		CHECK(sectionError(R"({"slab": {"blur": 4}})").find("base") != std::string::npos);
		CHECK(sectionError(R"({"9slab": {"base": "glass"}})").find("name") != std::string::npos);
		CHECK(sectionError(R"({"slab": {"base": "glass", "shine": 1}})").find("shine") != std::string::npos);
		CHECK(sectionError(R"({"slab": {"base": "glass", "blur": 4}})").empty());
	}
	SUBCASE("a tuning out of range is clamped where it is applied") {
		Built built(withPart(
		    R"("material": {"use": "glass", "blur": 500, "elevation": -3, "saturation": "{{state.big}}",
		        "mass": 0, "bounce": 7, "friction": -1})",
		    R"("state": {"big": 1e30},)"));
		const affresco::MaterialLook& look = built.look("part");
		CHECK(look.blur == doctest::Approx(affresco::materialLimits::maxGlassBlur));
		CHECK(look.elevation == doctest::Approx(0.0));
		CHECK(look.saturation == doctest::Approx(affresco::materialLimits::maxSaturation));
		CHECK(built.weight("part").mass == doctest::Approx(affresco::materialLimits::minMass));
		CHECK(built.weight("part").bounce == doctest::Approx(affresco::materialLimits::maxBounce));
		CHECK(built.weight("part").friction == doctest::Approx(0.0));
	}
	SUBCASE("NaN and infinities have no shadow, and no look that isn't finite") {
		constexpr float nan = std::numeric_limits<float>::quiet_NaN();
		constexpr float infinity = std::numeric_limits<float>::infinity();
		const affresco::Light light;
		for(const float elevation : {nan, infinity, -infinity}) {
			CAPTURE(elevation);
			const affresco::Shadow shadow = affresco::format::elevationShadow(elevation, light);
			CHECK(std::isfinite(shadow.offset.x));
			CHECK(std::isfinite(shadow.offset.y));
			CHECK(std::isfinite(shadow.blur));
		}
		CHECK_FALSE(affresco::format::elevationShadow(nan, light).isVisible());
		CHECK_FALSE(affresco::format::elevationShadow(infinity, light).isVisible()); // non-finite: the default, 0
		CHECK(affresco::format::elevationShadow(1000.0f, light).blur ==
		      doctest::Approx(affresco::materialLimits::maxElevation));
		const affresco::Shadow strange =
		    affresco::format::elevationShadow(8.0f, affresco::Light{.angle = nan, .height = infinity, .warmth = nan});
		CHECK(std::isfinite(strange.offset.x));
		CHECK(std::isfinite(strange.offset.y));
	}
}

TEST_CASE("materials: elevation casts a shadow away from the light, and the node's own shadow wins") {
	struct Side {
		int angle = 0;  ///< Where the light comes from.
		float x = 0.0f; ///< The shadow's offset across.
		float y = 0.0f; ///< And down.
	};
	// At a height of 45 degrees the shadow lies as far as the part stands
	for(const Side side :
	    {Side{0, 0.0f, 10.0f}, Side{90, -10.0f, 0.0f}, Side{180, 0.0f, -10.0f}, Side{270, 10.0f, 0.0f}}) {
		CAPTURE(side.angle);
		Built built(
		    withPart(R"("material": "lifted")",
			         R"("tokens": {"kit.lightAngle": )" + std::to_string(side.angle) +
			             R"(, "kit.lightHeight": 45}, "materials": {"lifted": {"base": "paper", "elevation": 10}},)"));
		const affresco::Shadow& shadow = built.panel("part").shadow();
		CHECK(shadow.isVisible());
		CHECK(shadow.offset.x == doctest::Approx(side.x).epsilon(0.001));
		CHECK(shadow.offset.y == doctest::Approx(side.y).epsilon(0.001));
		CHECK(shadow.blur == doctest::Approx(10.0));
		CHECK(built.window->light().angle == doctest::Approx(static_cast<float>(side.angle)));
		CHECK(built.window->light().height == doctest::Approx(45.0));
	}
	SUBCASE("the kit's light: from the top left, so the shadow falls right and down") {
		Built built(withPart(R"("material": "card")"));
		CHECK(built.panel("part").shadow().offset.x > 0.0f);
		CHECK(built.panel("part").shadow().offset.y > 0.0f);
		CHECK(built.window->light() == affresco::Light{});
	}
	SUBCASE("a node's own shadow wins") {
		Built built(withPart(R"("material": "card", "shadow": {"y": 2, "blur": 3, "color": "#00000080"})"));
		CHECK(built.panel("part").shadow().blur == doctest::Approx(3.0));
		CHECK(built.panel("part").shadow().offset.x == doctest::Approx(0.0));
	}
	SUBCASE("no elevation, no shadow") {
		Built built(withPart(R"("material": "matte")"));
		CHECK_FALSE(built.panel("part").shadow().isVisible());
	}
}

TEST_CASE("materials: the weight reaches the panel and its moves' spring") {
	Built built(withPart(R"("material": {"use": "metal", "mass": 5}, "morph": {"ms": 200})"));
	CHECK(built.weight("part").mass == doctest::Approx(5.0));
	const affresco::MorphTimingOverride timing = built.panel("part").morphTiming();
	REQUIRE(timing.spring);
	if(!timing.spring) return; // never: REQUIRE has stopped the test
	CHECK(timing.spring->mass == doctest::Approx(5.0));
	CHECK(timing.spring->bounce == doctest::Approx(0.35));
	CHECK(timing.ms == 200); // the node's own timing stays
}

TEST_CASE("materials: a state's material, and window.reducedTransparency") {
	Built built(withPart(R"("material": "paper", "hover": {"material": "metal"}, "type": "label",
		"text": "{{window.reducedTransparency ? 'opaque' : 'clear'}}")"));
	CHECK(built.look("part").kind == MaterialKind::Paper);
	const auto text = [&] { return dynamic_cast<affresco::Label&>(built.panel("part")).text(); };
	CHECK(text() == "clear");
	built.window->routeDisplay({.reducedTransparency = true});
	built.window->render();
	CHECK(text() == "opaque");
}

TEST_CASE("materials: (defmaterial name \"about\" {...}) is a member of \"materials\"") {
	const json document = affresco::lisp::buildDocument(affresco::lisp::readDocument(R"((ns kitchen.index)
(defmaterial slab "A heavy tile"
  {:base "paper" :elevation 4 :mass 2})
(defmaterial plain {:base "matte" :about "Its own about"})
(defscreen main
  (label#part :text "Tile" :material "slab"))
)",
	                                                                                 "index.screen.lisp"));
	REQUIRE(document.contains("materials"));
	CHECK(document["materials"]["slab"] ==
	      json{{"base", "paper"}, {"elevation", 4}, {"mass", 2}, {"about", "A heavy tile"}});
	CHECK(document["materials"]["plain"]["about"] == "Its own about");
	Built built(document.dump());
	CHECK(built.look("part").kind == MaterialKind::Paper);
	CHECK(built.weight("part").mass == doctest::Approx(2.0));
}

TEST_CASE("materials: the checker finds unknown names, values out of range and text too faint on its material") {
	const auto document = [](std::string_view part, std::string_view sections = "") {
		return withPart(part, sections);
	};
	SUBCASE("a sound material: nothing") {
		CHECK(findings(document(R"("material": "card")")).empty());
		CHECK(findings(document(R"("material": {"use": "glass", "blur": 10})")).empty());
	}
	SUBCASE("an unknown name, with a hint") {
		const std::vector<std::string> found = findings(document(R"("material": "glas")"));
		REQUIRE(found.size() == 1);
		CHECK(found[0].find("root.children[0].material: no material named 'glas'") != std::string::npos);
		CHECK(found[0].find("glass") != std::string::npos);
		CHECK(anyHas(findings(document(R"("hover": {"material": "nope"})")), "no material named 'nope'"));
	}
	SUBCASE("a value out of range or of the wrong type") {
		CHECK(anyHas(findings(document(R"("material": {"use": "glass", "blur": 500})")), "blur"));
		CHECK(anyHas(findings(document(R"("material": {"use": "glass", "mass": "heavy"})")), "mass"));
		CHECK(anyHas(findings(document(R"("material": 3)")), "a material is a name"));
	}
	SUBCASE("text under 4.5:1 on a tinted material") {
		const std::string faint = document(R"("material": "pale", "type": "label", "text": "Hi", "color": "#bbbbbb")",
		                                   R"("materials": {"pale": {"base": "glass", "tint": "#ffffffcc"}},)");
		CHECK(anyHas(findings(faint), "contrast on its material"));
		const std::string strong = document(R"("material": "pale", "type": "label", "text": "Hi", "color": "#111111")",
		                                    R"("materials": {"pale": {"base": "glass", "tint": "#ffffffee"}},)");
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
