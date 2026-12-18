/// @file
/// The promise of Morph, in pixels: every template, in each notation it is written in, shown in two hidden windows
/// on one manual clock, one with Morph on and one off, run through the same changes (MorphTwins.hpp). Once a morph
/// settles, the two windows draw the same pixels: from scratch, presented, and as their pictures draw them (retained
/// geometry and damage). And the measure of continuity: the first frame a morph draws, at the change, differs from
/// the last frame before it in few pixels (reported; held under a loose bound, so the test isn't brittle). And the
/// interrupted flight: a change that comes while another's flight runs, its first frame drawn later than any flight
/// lasts, draws the pixels Morph off draws at that frame, never the picture before either change.

#include "Headless.hpp"
#include "Helpers.hpp"
#include "MorphTwins.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

using affresco::test::Change;
using affresco::test::TemplateNotation;

namespace {

/// The share of pixels that differ between two pictures of one size.
/// @param a A picture: tightly packed RGB.
/// @param b Another, as large.
/// @return From 0 (the same) to 1 (every pixel differs); 1 if their sizes differ.
double differentShare(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
	if(a.size() != b.size() || a.empty()) return 1.0;
	std::size_t different = 0;
	for(std::size_t i = 0; i + 2u < a.size(); i += 3u)
		if(a[i] != b[i] || a[i + 1u] != b[i + 1u] || a[i + 2u] != b[i + 2u]) ++different;
	return static_cast<double>(different) / (static_cast<double>(a.size()) / 3.0);
}

/// A template shown in a hidden window of the application, with Morph on or off.
struct Shown {
	affresco::Screen screen;  ///< The template.
	affresco::Window* window; ///< Its window, owned by the application.

	/// Prepares a template as affrescoui_launcher does, and opens its window.
	/// @param screen The template.
	/// @param app The application.
	/// @param noHost Where its channels look for a host and find none.
	/// @return The window.
	static affresco::Window& open(affresco::Screen& screen, affresco::Application& app,
	                              const std::filesystem::path& noHost) {
		screen.setPlaceholderTypes(true);
		screen.setSocketDirectory(noHost);
		return screen.createWindow(app);
	}

	/// Loads a template and shows it.
	/// @param app The application, hidden windows on a manual clock.
	/// @param folder The template's folder, in one notation.
	/// @param morph Whether Morph is on.
	/// @param noHost Where its channels look for a host and find none.
	Shown(affresco::Application& app, const std::filesystem::path& folder, bool morph,
	      const std::filesystem::path& noHost)
	    : screen(affresco::test::loadTemplate(folder)), window(&open(screen, app, noHost)) {
		window->morph().setEnabled(morph);
		window->render();
	}
};

/// The two windows of a template and the clock they share.
struct Pair {
	affresco::detail::ManualClock& clock; ///< Their time.
	Shown& on;                            ///< Morph on.
	Shown& off;                           ///< Morph off.
};

/// What continuity measured over the changes that morphed.
struct Continuity {
	std::vector<double> shares{}; ///< Each morph's share of pixels changed at its first frame.
};

/// Runs one change on both windows: measures the morph's first frame against the last frame shown, lets it settle,
/// and compares the two windows' pixels.
/// @param change The change.
/// @param pair The windows.
/// @param continuity Where the first frames' measures go.
void runChange(const Change& change, Pair& pair, Continuity& continuity) {
	CAPTURE(change.name);
	affresco::Window& on = *pair.on.window;
	affresco::Window& off = *pair.off.window;
	const std::vector<std::uint8_t> last = affresco::detail::drawFromScratch(on, 1.0f, true);
	const std::uint64_t morphs = on.morph().statistics().morphs;
	std::string why;
	const bool appliedOn = change.run(pair.on.screen, on, why);
	REQUIRE(appliedOn == change.run(pair.off.screen, off, why));
	if(!appliedOn) return;
	on.render(); // laid out: the morph is planned, and its first frame drawn
	off.render();
	if(on.morph().statistics().morphs > morphs) {
		const double share = differentShare(last, affresco::detail::drawFromScratch(on, 1.0f, true));
		MESSAGE(change.name, ": ", share * 100.0, "% of the pixels changed at the morph's first frame");
		CHECK(share < 0.05);
		continuity.shares.push_back(share);
	}
	for(int run = 0; run < affresco::test::morphLimitFrames && on.morph().running(); ++run) {
		pair.clock.advance(affresco::test::frameMs);
		on.render();
		off.render();
	}
	REQUIRE_FALSE(on.morph().running());
	const std::vector<std::uint8_t> settled = affresco::detail::drawOffscreen(off, 1.0f);
	CHECK(affresco::detail::drawOffscreen(on, 1.0f) == settled);         // as its pictures draw it
	CHECK(affresco::detail::drawFromScratch(on, 1.0f, true) == settled); // as it shows now, from scratch
	CHECK(affresco::test::panelsOf(on) == affresco::test::panelsOf(off));
}

/// Runs two changes on both windows, the second while the first's flight runs, and draws the second's first frame
/// later than any flight lasts: both windows draw the same pixels at that frame. A change that takes effect at the
/// frame (an action, whose update the frame runs) starts its flight there, so it is compared once that settles.
/// @param first The change whose flight runs.
/// @param second The change that interrupts it.
/// @param pair The windows.
void runInterrupted(const Change& first, const Change& second, Pair& pair) {
	CAPTURE(first.name);
	CAPTURE(second.name);
	affresco::Window& on = *pair.on.window;
	affresco::Window& off = *pair.off.window;
	std::string why;
	const auto both = [&](const Change& change) {
		const bool applied = change.run(pair.on.screen, on, why);
		REQUIRE(applied == change.run(pair.off.screen, off, why));
	};
	both(first);
	for(int run = 0; run < 6; ++run) { // the first frame, then 80 ms of the flight
		if(run > 0) pair.clock.advance(affresco::test::frameMs);
		on.render();
		off.render();
	}
	const std::uint64_t captures = on.morph().statistics().captures;
	both(second);
	const bool capturedAtChange = on.morph().statistics().captures > captures;
	pair.clock.advance(affresco::test::morphLimitMs); // no frame until every flight is over
	on.render();
	off.render();
	for(int run = 0; !capturedAtChange && run < affresco::test::morphLimitFrames && on.morph().running(); ++run) {
		pair.clock.advance(affresco::test::frameMs);
		on.render();
		off.render();
	}
	CHECK_FALSE(on.morph().running());
	const std::vector<std::uint8_t> settled = affresco::detail::drawOffscreen(off, 1.0f);
	CHECK(affresco::detail::drawOffscreen(on, 1.0f) == settled);
	CHECK(affresco::detail::drawFromScratch(on, 1.0f, true) == settled);
	CHECK(affresco::test::panelsOf(on) == affresco::test::panelsOf(off));
}

} // namespace

TEST_CASE("morph settled: every template, in each notation, settles to the pixels it draws with Morph off") {
	const std::filesystem::path noHost =
	    std::filesystem::temp_directory_path() / ("affrescoui-morph-pixels-" + std::to_string(std::random_device{}()));
	affresco::detail::ManualClock clock;
	Continuity continuity;
	for(const TemplateNotation& notation : affresco::test::templateNotations(AFFRESCOUI_EXAMPLES_DIRECTORY)) {
		CAPTURE(notation.name);
		CAPTURE(notation.notation);
		affresco::Application app({&clock, true}); // hidden windows, Morph off unless a window turns it on
		Shown on(app, notation.folder, true, noHost);
		Shown off(app, notation.folder, false, noHost);
		REQUIRE(affresco::detail::drawOffscreen(*on.window, 1.0f) ==
		        affresco::detail::drawOffscreen(*off.window, 1.0f));
		Pair pair{clock, on, off};
		for(const Change& change : affresco::test::templateChanges(notation, on.screen))
			runChange(change, pair, continuity);
	}
	REQUIRE_FALSE(continuity.shares.empty());
	std::ranges::sort(continuity.shares);
	MESSAGE("continuity over ", continuity.shares.size(), " morphs: median ",
	        continuity.shares[continuity.shares.size() / 2u] * 100.0, "%, most ", continuity.shares.back() * 100.0,
	        "%");
}

TEST_CASE("morph settled: a change in flight whose frame comes late draws the pixels of Morph off") {
	const std::filesystem::path noHost =
	    std::filesystem::temp_directory_path() / ("affrescoui-morph-late-" + std::to_string(std::random_device{}()));
	affresco::detail::ManualClock clock;
	for(const TemplateNotation& notation : affresco::test::templateNotations(AFFRESCOUI_EXAMPLES_DIRECTORY)) {
		CAPTURE(notation.name);
		CAPTURE(notation.notation);
		affresco::Application app({&clock, true});
		Shown on(app, notation.folder, true, noHost);
		Shown off(app, notation.folder, false, noHost);
		Pair pair{clock, on, off};
		const std::vector<Change> changes = affresco::test::templateChanges(notation, on.screen);
		for(std::size_t i = 0; i + 1u < changes.size(); i += 2u) runInterrupted(changes[i], changes[i + 1u], pair);
	}
}
