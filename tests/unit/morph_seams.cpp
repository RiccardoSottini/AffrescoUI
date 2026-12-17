/// @file
/// Morph's seams, before Morph animates anything: the `morph` key of a node reaches its panel, the token
/// `kit.morphMs` resolves, AFFRESCOUI_MORPH reads, a headless window starts with Morph off, and a scenario may
/// turn it on.

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/automation/Scenarios.hpp>

#include <doctest/doctest.h>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

using affresco::MorphEasing;
using affresco::MorphPolicy;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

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
};

/// A screen whose root holds one panel with the given `morph` value.
/// @param morph The value, as JSON text.
/// @return The screen, as JSON text.
std::string withMorph(std::string_view morph) {
	return R"({"format": "affrescoui-screen", "version": 2, "root": {"id": "root", "type": "column", "children": [
		{"id": "part", "width": 10, "height": 10, "morph": )" +
	       std::string(morph) + "}]}}";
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

/// A screen with a panel as tall as the number token `kit.morphMs`.
/// @param tokens Its "tokens", as JSON text.
/// @return The screen, as JSON text.
std::string heightOfToken(std::string_view tokens) {
	return R"({"format": "affrescoui-screen", "version": 2, "tokens": )" + std::string(tokens) +
	       R"(, "root": {"id": "root", "type": "column", "children": [
		{"id": "part", "width": 10, "height": "@kit.morphMs"}]}})";
}

/// The error reading a scenarios file gives.
/// @param scenario One scenario, as JSON text.
/// @return Its message, or "" if it reads.
std::string scenarioError(std::string_view scenario) {
	try {
		static_cast<void>(affresco::automation::ScenarioFile::parse(
		    R"({"version": 2, "screen": "a.screen.json", "scenarios": [)" + std::string(scenario) + "]}",
		    "place.scenarios.json"));
	} catch(const std::exception& error) {
		return error.what();
	}
	return "";
}

} // namespace

TEST_CASE("morph seams: the morph key reaches its panel") {
	SUBCASE("no key: as its parent") {
		Built built(R"({"format": "affrescoui-screen", "version": 2, "root": {"id": "root"}})");
		CHECK(built.panel("root").morphPolicy() == MorphPolicy::Inherit);
		CHECK(built.panel("root").morphTiming().empty());
	}
	SUBCASE("true, false and \"all\"") {
		CHECK(Built(withMorph("true")).panel("part").morphPolicy() == MorphPolicy::Changes);
		CHECK(Built(withMorph("false")).panel("part").morphPolicy() == MorphPolicy::Off);
		CHECK(Built(withMorph(R"("all")")).panel("part").morphPolicy() == MorphPolicy::All);
	}
	SUBCASE("the object form sets the timing, and on the policy") {
		Built built(withMorph(R"({"on": "all", "ms": 120.4, "easing": "linear"})"));
		const affresco::Panel& part = built.panel("part");
		CHECK(part.morphPolicy() == MorphPolicy::All);
		CHECK(part.morphTiming().ms == 120);
		CHECK(part.morphTiming().easing == MorphEasing::Linear);
		CHECK(Built(withMorph(R"({"ms": 0})")).panel("part").morphPolicy() == MorphPolicy::Inherit);
		CHECK(Built(withMorph(R"({"ms": 2000})")).panel("part").morphTiming().ms == 2000);
		CHECK_FALSE(Built(withMorph(R"({"ms": 90})")).panel("part").morphTiming().easing);
		CHECK(Built(withMorph(R"({"easing": "inOut"})")).panel("part").morphTiming() ==
		      affresco::MorphTimingOverride{std::nullopt, MorphEasing::InOut});
	}
	SUBCASE("a revision changes it, and removing it puts it back") {
		Built built(withMorph(R"({"on": false, "ms": 90})"));
		REQUIRE(built.screen.applyRevision(R"({"set": {"#part/morph": "all"}})"));
		built.window->render();
		CHECK(built.panel("part").morphPolicy() == MorphPolicy::All);
		CHECK(built.panel("part").morphTiming().empty());
		REQUIRE(built.screen.applyRevision(R"({"remove": ["#part/morph"]})"));
		built.window->render();
		CHECK(built.panel("part").morphPolicy() == MorphPolicy::Inherit);
	}
	SUBCASE("other values are errors that say where") {
		CHECK(errorOf(withMorph("1")).contains(R"(morph: expected true, false, "all")"));
		CHECK(errorOf(withMorph(R"("some")")).contains("morph: expected"));
		CHECK(errorOf(withMorph(R"({"speed": 1})")).contains(R"(morph.speed: expected "on", "ms" or "easing")"));
		CHECK(errorOf(withMorph(R"({"ms": -1})")).contains("morph.ms: expected 0 to 2000 milliseconds"));
		CHECK(errorOf(withMorph(R"({"ms": 2001})")).contains("morph.ms: expected 0 to 2000 milliseconds"));
		CHECK(errorOf(withMorph(R"({"ms": "fast"})")).contains("morph.ms"));
		CHECK(errorOf(withMorph(R"({"easing": "bounce"})")).contains(R"(morph.easing: expected "settle")"));
		CHECK(errorOf(withMorph(R"({"on": 1})")).contains("morph.on: expected"));
	}
}

TEST_CASE("morph seams: the token kit.morphMs") {
	CHECK(Built(heightOfToken("{}")).panel("part").bounds().height() == doctest::Approx(260.0));
	// A document's own token of that name wins over the kit's
	CHECK(Built(heightOfToken(R"({"kit.morphMs": 120})")).panel("part").bounds().height() == doctest::Approx(120.0));
}

TEST_CASE("morph seams: AFFRESCOUI_MORPH and the window's switch") {
	CHECK(affresco::morphRequested(nullptr) == affresco::MorphMode::Auto);
	CHECK(affresco::morphRequested("") == affresco::MorphMode::Auto);
	CHECK(affresco::morphRequested("0") == affresco::MorphMode::Off);
	CHECK(affresco::morphRequested("1") == affresco::MorphMode::On);
	CHECK(affresco::morphRequested("yes") == affresco::MorphMode::Auto); // only 0 and 1 decide
	CHECK(affresco::ApplicationOptions{}.morph == affresco::MorphMode::Auto);

	const ManualClock clock;
	const auto window = createHeadlessWindow(40, 30, clock);
	affresco::Morph& morph = window->morph();
	CHECK_FALSE(morph.enabled()); // a headless window starts off
	CHECK_FALSE(morph.running());
	CHECK_FALSE(morph.wantsBeforePicture());
	CHECK(morph.timing().ms == 260);
	CHECK(morph.timing().easing == MorphEasing::Settle);
	morph.setTiming({5000, MorphEasing::Out});
	CHECK(morph.timing().ms == 2000);
	morph.setTiming({-3, MorphEasing::Out});
	CHECK(morph.timing().ms == 0);
	morph.setEnabled(true);
	CHECK(morph.enabled());
	// Until Morph is written, a capture changes nothing it shows
	morph.capture(affresco::MorphCause::Revision);
	window->render();
	CHECK_FALSE(morph.running());
	CHECK(morph.ghosts().empty());
	CHECK(std::as_const(window->root()).presentation().idle());
	CHECK_FALSE(window->root().hasPresentation());
}

TEST_CASE("morph seams: a scenario may turn Morph on") {
	CHECK(scenarioError(R"({"name": "a", "morph": true, "steps": []})").empty());
	CHECK(scenarioError(R"({"name": "a", "morph": "yes", "steps": []})").contains("scenarios[0].morph"));
	CHECK_FALSE(scenarioError(R"({"name": "a", "morphs": true, "steps": []})").empty()); // unknown keys still fail
	const auto file = affresco::automation::ScenarioFile::parse(
	    R"({"version": 2, "screen": "a.screen.json", "scenarios": [{"name": "a", "morph": true, "steps": []},
	    {"name": "b", "steps": []}]})",
	    "place.scenarios.json");
	CHECK(file.scenarios.at(0).morph);
	CHECK_FALSE(file.scenarios.at(1).morph);
}
