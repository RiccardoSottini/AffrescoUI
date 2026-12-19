/// @file
/// The promise of lenses, on panels: every template, in each notation it is written in, has each of its collections
/// shown through each lens of the kit that fits it, then as written again. Once the lens is cleared and its morph
/// settles, the window's panels are those of a twin that was never lensed, and the document, its history, the state
/// and the data changed only as the twin's did on the same clock (a template's timers keep running): a lens is the
/// person's view, and it writes nothing unless the person edits through it. Where a collection's items have an identity
/// and the lens draws each as a panel, they fly (MorphStatistics::movers). Headless windows on manual clocks, in verify
/// mode; the pixels are window/lenses_settled_pixels.cpp's.

#include "Headless.hpp"
#include "Helpers.hpp"
#include "MorphTwins.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <vector>

using affresco::test::TemplateNotation;

namespace {

/// One of the kit's lenses.
struct KitLens {
	std::string_view name{}; ///< Its component.
	bool panels = false;     ///< Whether it draws each item as a panel of its own, which can fly.
};

/// The kit's lenses, in the order the chooser offers them. The table is a native table: its rows are drawn by the
/// widget, not as panels, so its items cross-fade rather than fly.
constexpr std::array<KitLens, 4> kitLenses{
    {{"lens.table", false}, {"lens.board", true}, {"lens.calendar", true}, {"lens.gallery", true}}};

/// A template built on a headless window, with the errors it reports.
struct Twin {
	affresco::detail::ManualClock clock{}; ///< The window's time.
	std::unique_ptr<affresco::Window> window =
	    affresco::detail::createHeadlessWindow(1280, 800, clock); ///< Its window; outlives the screen.
	affresco::Screen screen;                                      ///< The template.
	std::vector<std::string> errors{};                            ///< What the screen reported.

	/// Loads and builds a template.
	/// @param folder Its folder, in one notation.
	/// @param morph Whether Morph is on.
	/// @param noHost Where its channels look for a host and find none.
	Twin(const std::filesystem::path& folder, bool morph, const std::filesystem::path& noHost)
	    : screen(affresco::test::loadTemplate(folder)) {
		screen.setPlaceholderTypes(true); // as affrescoui_launcher does
		screen.setSocketDirectory(noHost);
		screen.onError([this](const std::string& message) { errors.push_back(message); });
		window->morph().setEnabled(morph);
		screen.build(*window);
		window->render();
	}
};

/// What a lens may never change: the document, its history, the state and the data.
struct Written {
	std::string document{};         ///< The document, as JSON.
	std::size_t commits = 0;        ///< Its history's length.
	affresco::json state = nullptr; ///< The state.
	affresco::json data = nullptr;  ///< The data.

	/// Reads them off a screen.
	/// @param screen The screen.
	/// @return They.
	[[nodiscard]] static Written of(affresco::Screen& screen) {
		return {screen.documentJson(), screen.log().size(), affresco::json::parse(screen.stateJson()),
		        affresco::json::parse(screen.dataJson())};
	}

	/// What changed in the state and the data since an earlier reading, as JSON patches: a template's own timers
	/// change them with or without a lens.
	/// @param earlier The earlier reading.
	/// @return The state's patch and the data's.
	[[nodiscard]] affresco::json since(const Written& earlier) const {
		return {affresco::json::diff(earlier.state, state), affresco::json::diff(earlier.data, data)};
	}
};

/// Both twins' readings at one moment.
struct Readings {
	Written lensed{}; ///< The twin lenses are chosen on.
	Written plain{};  ///< The twin never lensed.
};

/// Checks that a lens wrote nothing: the lensed twin's document and history are as they were, and its state and data
/// changed exactly as the plain twin's did over the same frames.
/// @param before The readings before the lens was chosen.
/// @param lensed The twin lenses are chosen on.
/// @param plain The twin never lensed.
void checkWrittenNothing(const Readings& before, affresco::Screen& lensed, affresco::Screen& plain) {
	const Written now = Written::of(lensed);
	CHECK(now.document == before.lensed.document);
	CHECK(now.commits == before.lensed.commits);
	CHECK(now.since(before.lensed) == Written::of(plain).since(before.plain));
}

/// Runs frames on both twins, a frame step apart and at the same times, until the lensed one's morph settles.
/// @param lensed The twin lenses are chosen on.
/// @param plain The twin never lensed.
/// @return Whether the morph settled within affresco::test::morphLimitMs.
bool runBothOut(Twin& lensed, Twin& plain) {
	lensed.window->runDeferredTasks();
	plain.window->runDeferredTasks();
	lensed.window->render(); // the lens is laid out: its morph is planned here
	plain.window->render();
	for(int run = 0; run < affresco::test::morphLimitFrames && lensed.window->morph().running(); ++run) {
		lensed.clock.advance(affresco::test::frameMs);
		plain.clock.advance(affresco::test::frameMs);
		lensed.window->render();
		plain.window->render();
	}
	return !lensed.window->morph().running();
}

/// What a template's run through its lenses found.
struct Tally {
	std::size_t collections = 0; ///< Collections the screen offers.
	std::size_t lensed = 0;      ///< Lenses chosen (each fitting lens of each collection).
	std::size_t flown = 0;       ///< Of those, on items with an identity, the ones whose items flew.
	std::size_t identified = 0;  ///< Lenses chosen on collections whose items have an identity.
};

/// Shows a collection through one lens, then as written again, and checks the promise.
/// @param collection The collection.
/// @param lens The lens.
/// @param lensed The twin the lens is chosen on.
/// @param plain The twin never lensed.
/// @param tally What the run found so far.
void runLens(const affresco::format::Collection& collection, const KitLens& lens, Twin& lensed, Twin& plain,
             Tally& tally) {
	CAPTURE(lens.name);
	const Readings before{Written::of(lensed.screen), Written::of(plain.screen)};
	const std::uint64_t movers = lensed.window->morph().statistics().movers;
	if(!lensed.screen.setLens(collection.address, lens.name)) return; // it doesn't fit the shape
	++tally.lensed;
	CHECK(runBothOut(lensed, plain));
	CHECK(lensed.screen.lenses().size() == 1u);
	checkWrittenNothing(before, lensed.screen, plain.screen);
	if(lens.panels && !collection.shape.identity.empty()) {
		++tally.identified;
		if(lensed.window->morph().statistics().movers > movers) ++tally.flown;
		else MESSAGE(collection.address, " through ", lens.name, ": no item flew");
	}
	REQUIRE(lensed.screen.setLens(collection.address, ""));
	CHECK(runBothOut(lensed, plain));
	CHECK(lensed.screen.lenses().empty());
	CHECK(lensed.window->morph().ghosts().empty());
	CHECK(affresco::test::panelsOf(*lensed.window) == affresco::test::panelsOf(*plain.window)); // the promise
	checkWrittenNothing(before, lensed.screen, plain.screen);
}

} // namespace

TEST_CASE("lenses settled: every template, in each notation, comes back from every fitting lens as written") {
	affresco::test::verifyNextRuntimes(true); // every update is checked against a full pass as well
	const std::filesystem::path noHost = std::filesystem::temp_directory_path() /
	                                     ("affrescoui-lenses-no-host-" + std::to_string(std::random_device{}()));
	const std::vector<TemplateNotation> templates = affresco::test::templateNotations(AFFRESCOUI_EXAMPLES_DIRECTORY);
	REQUIRE(templates.size() >= 8u);
	Tally all;
	for(const TemplateNotation& notation : templates) {
		CAPTURE(notation.name);
		CAPTURE(notation.notation);
		Twin lensed(notation.folder, true, noHost);
		Twin plain(notation.folder, false, noHost);
		REQUIRE(affresco::test::panelsOf(*lensed.window) == affresco::test::panelsOf(*plain.window));
		Tally tally;
		for(const affresco::format::Collection& collection : lensed.screen.collections()) {
			CAPTURE(collection.address);
			++tally.collections;
			for(const KitLens& lens : kitLenses) runLens(collection, lens, lensed, plain, tally);
		}
		CHECK(lensed.errors == plain.errors); // a lens reports nothing the app doesn't
		MESSAGE(notation.name, " (", notation.notation, "): ", tally.collections, " collections, ", tally.lensed,
		        " lenses, ", tally.flown, " of ", tally.identified, " with an identity flew");
		CHECK(plain.window->morph().statistics().morphs == 0u);
		all.collections += tally.collections;
		all.lensed += tally.lensed;
		all.flown += tally.flown;
		all.identified += tally.identified;
	}
	CHECK(all.collections > 0u);
	CHECK(all.lensed > 0u);
	CHECK(all.identified > 0u);
	CHECK(all.flown == all.identified); // items with an identity fly, by their item key
	affresco::test::verifyNextRuntimes(false);
}
