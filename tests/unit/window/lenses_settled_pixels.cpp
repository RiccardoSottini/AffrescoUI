/// @file
/// The promise of lenses, in pixels: every template, in each notation it is written in, shown in two hidden windows
/// on one manual clock, one with Morph on and one off. Each collection of the first is shown through each lens of the
/// kit that fits it, then as written again; the second is never lensed. Once the lens is cleared and its morph
/// settles, the two windows draw the same pixels: from scratch, presented, and as their pictures draw them (retained
/// geometry and damage). The panels and what the lens may not write are lenses_settled.cpp's.

#include "Headless.hpp"
#include "Helpers.hpp"
#include "MorphTwins.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

using affresco::test::TemplateNotation;

namespace {

/// The kit's lenses, in the order the chooser offers them.
constexpr std::array<const char*, 4> kitLenses{"lens.table", "lens.board", "lens.calendar", "lens.gallery"};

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
	Shown& lensed;                        ///< Lenses chosen, Morph on.
	Shown& plain;                         ///< Never lensed, Morph off.

	/// Runs frames on both windows at the same times until the lensed one's morph settles.
	/// @return Whether it settled within affresco::test::morphLimitFrames.
	bool runOut() {
		affresco::Window& on = *lensed.window;
		affresco::Window& off = *plain.window;
		on.runDeferredTasks();
		off.runDeferredTasks();
		on.render(); // the lens is laid out: its morph is planned here
		off.render();
		for(int run = 0; run < affresco::test::morphLimitFrames && on.morph().running(); ++run) {
			clock.advance(affresco::test::frameMs);
			on.render();
			off.render();
		}
		return !on.morph().running();
	}
};

/// Shows a collection through one lens, then as written again, and compares the two windows' pixels.
/// @param address The collection's address.
/// @param lens The lens.
/// @param pair The windows.
/// @return Whether the lens fitted the collection.
bool runLens(const std::string& address, const char* lens, Pair& pair) {
	const std::string name = lens;
	CAPTURE(name);
	if(!pair.lensed.screen.setLens(address, name)) return false; // it doesn't fit the collection's shape
	REQUIRE(pair.runOut());
	REQUIRE(pair.lensed.screen.setLens(address, ""));
	REQUIRE(pair.runOut());
	affresco::Window& on = *pair.lensed.window;
	affresco::Window& off = *pair.plain.window;
	const std::vector<std::uint8_t> settled = affresco::detail::drawOffscreen(off, 1.0f);
	CHECK(affresco::detail::drawOffscreen(on, 1.0f) == settled);         // as its pictures draw it
	CHECK(affresco::detail::drawFromScratch(on, 1.0f, true) == settled); // as it shows now, from scratch
	return true;
}

} // namespace

TEST_CASE("lenses settled: every template, in each notation, draws the pixels it drew before a lens, once cleared") {
	const std::filesystem::path noHost =
	    std::filesystem::temp_directory_path() / ("affrescoui-lens-pixels-" + std::to_string(std::random_device{}()));
	affresco::detail::ManualClock clock;
	std::size_t lensed = 0;
	for(const TemplateNotation& notation : affresco::test::templateNotations(AFFRESCOUI_EXAMPLES_DIRECTORY)) {
		CAPTURE(notation.name);
		CAPTURE(notation.notation);
		affresco::Application app({&clock, true}); // hidden windows, Morph off unless a window turns it on
		Shown on(app, notation.folder, true, noHost);
		Shown off(app, notation.folder, false, noHost);
		REQUIRE(affresco::detail::drawOffscreen(*on.window, 1.0f) ==
		        affresco::detail::drawOffscreen(*off.window, 1.0f));
		Pair pair{clock, on, off};
		for(const affresco::format::Collection& collection : on.screen.collections()) {
			CAPTURE(collection.address);
			for(const char* lens : kitLenses)
				if(runLens(collection.address, lens, pair)) ++lensed;
		}
	}
	MESSAGE(lensed, " lenses chosen and cleared");
	CHECK(lensed > 0u);
}
