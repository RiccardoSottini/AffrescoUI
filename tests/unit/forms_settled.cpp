/// @file
/// The promise of forms, on panels: every template, in each notation it is written in, is pinned to each of its forms
/// and narrowed and widened across their widths, then unpinned at its own size again. Once its morph settles, the
/// window's panels are those of a twin that was never pinned nor resized, and a pin changed nothing but what is shown:
/// the document, its history, the state and the data changed only as the twin's did on the same clock (a template's
/// timers keep running). A template without forms shows "full" at every width and refuses every pin but "auto" and
/// "full". Headless windows on manual clocks, in verify mode.

#include "Headless.hpp"
#include "Helpers.hpp"
#include "MorphTwins.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <random>
#include <string>
#include <vector>

using affresco::test::TemplateNotation;

namespace {

/// The widths every template is narrowed to (each clamped to its window's minimum width): wide, a tablet's, a
/// phone's, and narrower than any form's bound.
constexpr std::array<int, 4> widths{1600, 700, 380, 200};

/// A template on a headless window.
struct Twin {
	affresco::detail::ManualClock clock{}; ///< The window's time.
	std::unique_ptr<affresco::Window> window =
	    affresco::detail::createHeadlessWindow(1280, 800, clock); ///< Its window; outlives the screen.
	affresco::Screen screen;                                      ///< The template.
	std::vector<std::string> errors{};                            ///< What the screen reported.

	/// Loads and builds a template, as affrescoui_launcher does but with no host to talk to.
	/// @param folder The template's folder.
	/// @param morph Whether Morph is on.
	/// @param noHost A socket folder no host listens in.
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

/// What a screen has written: its document, its history's length, its state and its data.
struct Written {
	std::string document{};         ///< The document, as JSON.
	std::size_t commits = 0;        ///< Its history's length.
	affresco::json state = nullptr; ///< The state.
	affresco::json data = nullptr;  ///< The data.

	/// Reads it from a screen.
	/// @param screen The screen.
	/// @return What it has written.
	[[nodiscard]] static Written of(affresco::Screen& screen) {
		return {screen.documentJson(), screen.log().size(), affresco::json::parse(screen.stateJson()),
		        affresco::json::parse(screen.dataJson())};
	}

	/// How the state and data changed since an earlier reading.
	/// @param earlier The earlier reading.
	/// @return The two JSON patches, state then data.
	[[nodiscard]] affresco::json since(const Written& earlier) const {
		return {affresco::json::diff(earlier.state, state), affresco::json::diff(earlier.data, data)};
	}
};

/// Runs both twins' deferred work and frames, a frame step apart, until the formed one's morph ends.
/// @param formed The twin pinned and resized, Morph on.
/// @param plain The twin never pinned nor resized.
/// @return Whether the morph ended in time.
bool runBothOut(Twin& formed, Twin& plain) {
	formed.window->runDeferredTasks();
	plain.window->runDeferredTasks();
	formed.window->render(); // a switch is laid out here: its morph is planned
	plain.window->render();
	for(int run = 0; run < affresco::test::morphLimitFrames && formed.window->morph().running(); ++run) {
		formed.clock.advance(affresco::test::frameMs);
		plain.clock.advance(affresco::test::frameMs);
		formed.window->render();
		plain.window->render();
	}
	return !formed.window->morph().running();
}

/// Checks that, since two readings, the formed twin wrote nothing its plain twin didn't.
/// @param formed The formed twin's reading before.
/// @param plain The plain twin's reading before.
/// @param formedTwin The twin pinned or resized.
/// @param plainTwin Its plain twin.
void checkWrittenNothing(const Written& formed, const Written& plain, Twin& formedTwin, Twin& plainTwin) {
	const Written now = Written::of(formedTwin.screen);
	CHECK(now.document == formed.document);
	CHECK(now.commits == formed.commits);
	CHECK(now.since(formed) == Written::of(plainTwin.screen).since(plain));
}

/// Pins each of a template's forms in turn, then unpins it: each pin shows its form, and writes nothing.
/// @param formed The twin pinned.
/// @param plain Its twin.
/// @return How many forms were pinned.
std::size_t pinEach(Twin& formed, Twin& plain) {
	std::size_t pinned = 0;
	for(const affresco::format::FormInfo& form : formed.screen.forms()) {
		CAPTURE(form.name);
		const Written formedBefore = Written::of(formed.screen);
		const Written plainBefore = Written::of(plain.screen);
		REQUIRE(formed.screen.setForm(form.name));
		CHECK(runBothOut(formed, plain));
		CHECK(formed.screen.form() == form.name);
		checkWrittenNothing(formedBefore, plainBefore, formed, plain);
		++pinned;
	}
	REQUIRE(formed.screen.setForm("auto"));
	CHECK(runBothOut(formed, plain));
	return pinned;
}

/// Narrows and widens a template across the widths, then sets its own size back: each choice is a form it has, and
/// the document and its history never change.
/// @param formed The twin resized.
/// @param plain Its twin, kept at its size.
/// @param shown Every form shown on the way is added to it.
void resizeAcross(Twin& formed, Twin& plain, std::vector<std::string>& shown) {
	const int width = formed.window->width();
	const int height = formed.window->height();
	const Written before = Written::of(formed.screen);
	for(const int narrowed : widths) {
		CAPTURE(narrowed);
		formed.window->setSize(narrowed, height);
		CHECK(runBothOut(formed, plain));
		const std::string form = formed.screen.form();
		const bool known = form == "full" || std::ranges::any_of(formed.screen.forms(),
		                                                         [&](const auto& info) { return info.name == form; });
		CHECK(known);
		if(std::ranges::find(shown, form) == shown.end()) shown.push_back(form);
	}
	formed.window->setSize(width, height);
	CHECK(runBothOut(formed, plain));
	const Written after = Written::of(formed.screen);
	CHECK(after.document == before.document);
	CHECK(after.commits == before.commits);
}

} // namespace

TEST_CASE("forms settled: every template, in each notation, comes back from each form and each width as written") {
	affresco::test::verifyNextRuntimes(true); // every update is checked against a full pass as well
	const std::filesystem::path noHost =
	    std::filesystem::temp_directory_path() / ("affrescoui-forms-no-host-" + std::to_string(std::random_device{}()));
	const std::vector<TemplateNotation> templates = affresco::test::templateNotations(AFFRESCOUI_EXAMPLES_DIRECTORY);
	REQUIRE(templates.size() >= 8u);
	std::size_t withForms = 0;
	for(const TemplateNotation& notation : templates) {
		CAPTURE(notation.name);
		CAPTURE(notation.notation);
		Twin formed(notation.folder, true, noHost);
		Twin plain(notation.folder, false, noHost);
		const std::string original = affresco::test::panelsOf(*plain.window);
		REQUIRE(affresco::test::panelsOf(*formed.window) == original);
		if(formed.screen.forms().empty()) {
			CHECK(formed.screen.form() == "full");
			CHECK_FALSE(formed.screen.setForm("mini"));
			CHECK(formed.screen.setForm("auto"));
		} else {
			++withForms;
		}
		const std::size_t pinned = pinEach(formed, plain);
		std::vector<std::string> shown;
		resizeAcross(formed, plain, shown);
		CHECK(formed.window->morph().ghosts().empty());
		CHECK(formed.screen.form() == plain.screen.form());
		CHECK(affresco::test::panelsOf(*formed.window) == affresco::test::panelsOf(*plain.window)); // the promise
		CHECK(formed.errors == plain.errors); // a form reports nothing the app doesn't
		CHECK(plain.window->morph().statistics().morphs == 0u);
		MESSAGE(notation.name, " (", notation.notation, "): ", formed.screen.forms().size(), " forms, ", pinned,
		        " pinned, ", shown.size(), " shown by width");
	}
	MESSAGE(withForms, " of ", templates.size(), " templates and notations have forms");
	affresco::test::verifyNextRuntimes(false);
}
