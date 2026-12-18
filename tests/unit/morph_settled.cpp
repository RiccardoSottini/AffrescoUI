/// @file
/// The promise of Morph, on panels: every template, in each notation it is written in, run twice through the same
/// changes (the benchmarks' canonical edits, an undo, a restore, a theme switch, a state step under `morph: "all"`),
/// once with Morph on and once off. Once a morph settles, the two windows' panels are the same: frames, looks,
/// texts, visibility, and no presentation left. Morph is a picture only. Headless windows on manual clocks, in verify
/// mode; the pixels are window/morph_settled_pixels.cpp's.

#include "Headless.hpp"
#include "Helpers.hpp"
#include "MorphTwins.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <vector>

using affresco::test::Change;
using affresco::test::TemplateNotation;

namespace {

/// A template built on a headless window, with Morph on or off.
struct Twin {
	affresco::detail::ManualClock clock{}; ///< The window's time.
	std::unique_ptr<affresco::Window> window =
	    affresco::detail::createHeadlessWindow(1280, 800, clock); ///< Its window.
	affresco::Screen screen;                                      ///< The template.

	/// Loads and builds a template.
	/// @param folder Its folder, in one notation.
	/// @param morph Whether Morph is on.
	/// @param noHost Where its channels look for a host and find none.
	Twin(const std::filesystem::path& folder, bool morph, const std::filesystem::path& noHost)
	    : screen(affresco::test::loadTemplate(folder)) {
		screen.setPlaceholderTypes(true); // as affrescoui_launcher does
		screen.setSocketDirectory(noHost);
		window->morph().setEnabled(morph);
		screen.build(*window);
		window->render();
	}
};

/// Runs frames on both twins, a frame step apart and at the same times, until the morphing one settles.
/// @param on The twin with Morph on.
/// @param off The twin with Morph off.
/// @return Whether the morph settled within affresco::test::morphLimitMs.
bool runBothOut(Twin& on, Twin& off) {
	on.window->render(); // the change is laid out: its morph is planned here
	off.window->render();
	for(int run = 0; run < affresco::test::morphLimitFrames && on.window->morph().running(); ++run) {
		on.clock.advance(affresco::test::frameMs);
		off.clock.advance(affresco::test::frameMs);
		on.window->render();
		off.window->render();
	}
	return !on.window->morph().running();
}

/// Waits out the last seconds of a minute, so a change's commits on both twins carry the same minute. Commits are
/// stamped by the wall clock, and a review history shows them to the minute, so twins a minute apart would differ.
void awayFromMinuteTurn() {
	using namespace std::chrono;
	const auto now = system_clock::now();
	const auto intoMinute = now.time_since_epoch() % minutes(1);
	if(intoMinute >= seconds(55)) std::this_thread::sleep_for(minutes(1) - intoMinute + milliseconds(10));
}

/// What a template's run through its changes found.
struct Tally {
	std::size_t changed = 0; ///< Changes that changed what the window shows.
	std::size_t morphed = 0; ///< Of those, the ones whose morph had participants or cross-faded.
	std::size_t refused = 0; ///< Changes both screens refused (a document edit on a program, say).
};

/// Runs one change on both twins, lets the morph settle, and compares their panels.
/// @param change The change.
/// @param on The twin with Morph on.
/// @param off The twin with Morph off.
/// @param tally What the run found so far.
void runChange(const Change& change, Twin& on, Twin& off, Tally& tally) {
	CAPTURE(change.name);
	const std::string before = affresco::test::panelsOf(*off.window);
	const affresco::MorphStatistics was = on.window->morph().statistics();
	awayFromMinuteTurn();
	std::string whyOn;
	std::string whyOff;
	const bool appliedOn = change.run(on.screen, *on.window, whyOn);
	const bool appliedOff = change.run(off.screen, *off.window, whyOff);
	REQUIRE(appliedOn == appliedOff);
	if(!appliedOn) {
		CHECK(affresco::test::withoutHashes(whyOn) == affresco::test::withoutHashes(whyOff));
		MESSAGE(change.name, ": refused: ", whyOn);
		++tally.refused;
		return;
	}
	CHECK(runBothOut(on, off));
	const std::string settled = affresco::test::panelsOf(*on.window);
	CHECK(settled == affresco::test::panelsOf(*off.window)); // the promise: settled equals off
	CHECK(on.window->morph().ghosts().empty());
	const affresco::MorphStatistics& now = on.window->morph().statistics();
	if(settled == before) return;
	++tally.changed;
	if(now.participants > was.participants || now.crossFades > was.crossFades) ++tally.morphed;
	else MESSAGE(change.name, ": shown differently, without a morph");
}

} // namespace

TEST_CASE("morph settled: every template, in each notation, settles to the panels it has with Morph off") {
	affresco::test::verifyNextRuntimes(true); // every update is checked against a full pass as well
	const std::filesystem::path noHost =
	    std::filesystem::temp_directory_path() / ("affrescoui-morph-no-host-" + std::to_string(std::random_device{}()));
	const std::vector<TemplateNotation> templates = affresco::test::templateNotations(AFFRESCOUI_EXAMPLES_DIRECTORY);
	REQUIRE(templates.size() >= 8u);
	for(const TemplateNotation& notation : templates) {
		CAPTURE(notation.name);
		CAPTURE(notation.notation);
		Twin on(notation.folder, true, noHost);
		Twin off(notation.folder, false, noHost);
		REQUIRE(affresco::test::panelsOf(*on.window) == affresco::test::panelsOf(*off.window));
		Tally tally;
		for(const Change& change : affresco::test::templateChanges(notation, on.screen))
			runChange(change, on, off, tally);
		MESSAGE(notation.name, " (", notation.notation, "): ", tally.changed, " changes shown, ", tally.morphed,
		        " morphed, ", tally.refused, " refused");
		CHECK(tally.changed > 0u);
		CHECK(tally.morphed > 0u); // Morph really ran on this template
		CHECK(off.window->morph().statistics().participants == 0u);
		CHECK(off.window->morph().statistics().morphs == 0u);
	}
	affresco::test::verifyNextRuntimes(false);
}
