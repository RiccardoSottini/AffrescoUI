/// @file
/// The history film in the host's Changes window (apps/ui/launcher/ChangesWindow.cpp, VERSION_CONTROL.md, "The history
/// film"): its strip lists where the film is and pages main's history, a scrub is bounded and the same scrub twice
/// changes nothing, the arrow keys step one commit and Escape goes back to now, Play runs on the window's clock to now
/// and stops, Pause stops where it is, and Restore brings a past version back as the person's change. The list shows
/// the commit the film shows. A scrub shows the commit, settled, as the app that commit built, where the thumb is on
/// one; between two, the step's morph waits at the thumb's progress, drawn at its start as the commit before and at its
/// end as the commit after, pixel for pixel; and once the film ends the window's morphs run on the clock again.
///
/// Built into affrescoui_window_tests: it draws in hidden windows.

#include "../../../apps/ui/launcher/ChangesWindow.hpp"

#include "Headless.hpp" // ManualClock, drawFromScratch

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

using affresco::json;
using affresco::Screen;

namespace {

/// An app whose bar grows and whose title changes, commit by commit, so that each commit looks its own.
constexpr const char* filmScreen = R"json({
	"format": "affrescoui-screen", "version": 2,
	"permissions": { "allow": ["studio"], "ask": ["agent"] },
	"window": { "title": "app", "width": 320, "height": 200 },
	"root": { "id": "root", "color": "#101820", "children": [
		{ "id": "bar", "color": "#3a7bd5", "width": 40, "height": 30 },
		{ "id": "title", "type": "label", "text": "One", "width": 200, "height": 20 }] } })json";

/// The host's screen file.
/// @param notation "json" or "lisp".
/// @return Its path.
std::filesystem::path changesScreen(const std::string& notation) {
	return std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "shared" / "host" / ("changes.screen." + notation);
}

/// A screen's state.
/// @param screen The screen.
/// @return It.
json stateOf(const Screen& screen) { return json::parse(screen.stateJson()); }

/// Applies five changes as the person's studio, each a wider bar and a new title.
/// @param screen The app.
/// @return main's commits, oldest first: the first document's and the five.
std::vector<std::string> commitFive(Screen& screen) {
	for(int step = 2; step <= 6; ++step) {
		const json patch = {
		    {{"op", "replace"}, {"path", "/root/children/0/width"}, {"value", 40 * step}},
		    {{"op", "replace"}, {"path", "/root/children/1/text"}, {"value", "Step " + std::to_string(step)}}};
		const affresco::RevisionResult result = screen.versions().submit(
		    {{"author", "studio"}, {"message", "Step " + std::to_string(step)}, {"patch", patch}});
		CAPTURE(result.error);
		REQUIRE(result.status == affresco::RevisionStatus::Applied);
	}
	std::vector<std::string> ids;
	for(const affresco::CommitInfo& commit : screen.versions().log()) ids.push_back(commit.id);
	REQUIRE(ids.size() == 6);
	return ids;
}

/// Presses the shortcut that opens the Changes window, and lets it ask its host what to show.
/// @param window The app's window.
/// @param changes The host's window on it.
/// @return The window's screen.
Screen& openChanges(affresco::Window& window, const host::ChangesWindow& changes) {
	affresco::KeyEvent press;
	press.key = affresco::Key::D;
	press.action = affresco::Action::Press;
#ifdef __APPLE__
	press.mods.bits = 0x0008 | 0x0001; // Super and Shift
#else
	press.mods.bits = 0x0002 | 0x0001; // Control and Shift
#endif
	window.routeKey(press);
	REQUIRE(changes.opened() != nullptr);
	changes.opened()->runAction("changes.refresh", window.root());
	return *changes.opened();
}

/// Lays the Changes window out, so that what its state shows is built.
/// @param own The Changes window's screen.
/// @return Its window.
affresco::Window& layOut(Screen& own) {
	affresco::Panel* root = own.find("changesRoot");
	REQUIRE(root != nullptr);
	REQUIRE(root->window() != nullptr);
	root->window()->render();
	return *root->window();
}

/// Where the film is, as the strip last heard it from its host.
/// @param own The Changes window's screen.
/// @param window The app's window, whose root sends the refresh.
/// @return `{total, at, t, active, playing, commit}`.
json filmOf(Screen& own, affresco::Window& window) {
	own.runAction("changes.refresh", window.root());
	return stateOf(own)["list"]["film"];
}

/// Moves the strip's thumb, as a drag does.
/// @param own The Changes window's screen.
/// @param window The app's window.
/// @param value Where: a commit's place on main, and how far toward the next.
/// @return What the host answered: where the film is.
json scrubTo(Screen& own, affresco::Window& window, double value) {
	own.runAction("changes.scrubFilm", window.root(), json{{"value", value}}.dump());
	return stateOf(own)["filmAnswer"];
}

/// Presses a key on the strip's slider, in the Changes window.
/// @param own The Changes window's screen.
/// @param key The key.
void pressOnSlider(Screen& own, affresco::Key key) {
	layOut(own);
	affresco::Panel* slider = own.find("changesFilmSlider");
	REQUIRE(slider != nullptr);
	REQUIRE(slider->window() != nullptr);
	slider->window()->setFocus(slider);
	affresco::KeyEvent press;
	press.key = key;
	press.action = affresco::Action::Press;
	slider->window()->routeKey(press);
}

/// The settled picture of the app a commit built, drawn in a window of its own.
/// @param app The application.
/// @param screen The app, whose version control knows the commit.
/// @param commit The commit.
/// @return Its pixels.
std::vector<std::uint8_t> pictureOf(affresco::Application& app, Screen& screen, const std::string& commit) {
	const std::optional<json> document = screen.versions().documentAt(commit);
	REQUIRE(document.has_value());
	Screen alone = Screen::fromString(document.value_or(json()).dump(), {});
	affresco::Window& window = alone.createWindow(app);
	return affresco::detail::drawFromScratch(window, 1.0f);
}

} // namespace

TEST_CASE("history film: the strip hears where the film is, and pages main's history") {
	for(const std::string notation : {"json", "lisp"}) { // the window in either notation
		CAPTURE(notation);
		affresco::Application app({nullptr, true});
		Screen screen = Screen::fromString(filmScreen, {});
		affresco::Window& window = screen.createWindow(app);
		const host::ChangesWindow changes(app, screen, window, changesScreen(notation), {});
		const std::vector<std::string> ids = commitFive(screen);
		Screen& own = openChanges(window, changes);

		const json film = stateOf(own)["list"]["film"];
		CHECK(film["total"] == 6);
		CHECK(film["active"] == false); // now: the thumb at the right end
		CHECK(film["at"] == 5);
		CHECK(film["playing"] == false);
		CHECK(film["commit"]["id"] == ids.back());
		CHECK(stateOf(own)["filmValue"] == 5);

		own.runAction("changes.historyPage", window.root(), json{{"from", 2}, {"limit", 3}}.dump());
		json page = stateOf(own)["historyPage"];
		CHECK(page["total"] == 6);
		CHECK(page["from"] == 2);
		REQUIRE(page["commits"].size() == 3);
		CHECK(page["commits"][0]["id"] == ids[2]); // oldest first
		CHECK(page["commits"][0]["message"] == "Step 3");
		CHECK(page["commits"][0]["author"] == "studio");
		CHECK_FALSE(page["commits"][0]["when"].get<std::string>().empty());
		CHECK(page["commits"][2]["id"] == ids[4]);

		own.runAction("changes.historyPage", window.root(), json{{"from", 99}, {"limit", 0}}.dump());
		page = stateOf(own)["historyPage"];
		CHECK(page["from"] == 6); // bounded: past the end, nothing
		CHECK(page["commits"].empty());
		CHECK_FALSE(screen.previewedCommit()); // reading the history shows nothing
	}
}

TEST_CASE("history film: a scrub is bounded, the same scrub twice changes nothing, and nothing is committed") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		affresco::Application app({nullptr, true});
		Screen screen = Screen::fromString(filmScreen, {});
		affresco::Window& window = screen.createWindow(app);
		const host::ChangesWindow changes(app, screen, window, changesScreen(notation), {});
		const std::vector<std::string> ids = commitFive(screen);
		Screen& own = openChanges(window, changes);

		json answer = scrubTo(own, window, 1.25);
		CHECK(answer["active"] == true);
		CHECK(answer["at"] == 1);
		CHECK(answer["t"].get<double>() == doctest::Approx(0.25));
		CHECK(answer["commit"]["id"] == ids[1]);   // the nearest to the thumb
		CHECK(screen.previewedCommit() == ids[2]); // the step from the second commit to the third, held
		CHECK(stateOf(own)["filmValue"].get<double>() == doctest::Approx(1.25));
		CHECK(scrubTo(own, window, 1.25) == answer);
		CHECK(screen.previewedCommit() == ids[2]);

		answer = scrubTo(own, window, 99.0); // past now: now, shown settled
		CHECK(answer["at"] == 5);
		CHECK(answer["t"] == 0);
		CHECK(screen.previewedCommit() == ids[5]);
		answer = scrubTo(own, window, -3.0); // before the oldest: the oldest, shown settled
		CHECK(answer["at"] == 0);
		CHECK(answer["t"] == 0);
		CHECK(screen.previewedCommit() == ids[0]);

		scrubTo(own, window, 2.0); // the list shows the commit the film shows
		CHECK(stateOf(own)["view"]["commit"] == ids[2]);
		scrubTo(own, window, 3.75); // dragged between two: the half-second refresh shows the nearest to the thumb
		CHECK(stateOf(own)["view"]["commit"] == ids[2]);
		filmOf(own, window);
		CHECK(stateOf(own)["view"]["commit"] == ids[4]);
		answer = scrubTo(own, window, -3.0);

		CHECK(screen.versions().log().size() == 6); // a film never commits
		CHECK(screen.versions().head().id == ids[5]);
		CHECK(filmOf(own, window)["active"] == true); // the half-second refresh keeps it

		own.runAction("changes.backToNow", window.root());
		CHECK_FALSE(screen.previewedCommit());
		const json film = filmOf(own, window);
		CHECK(film["active"] == false);
		CHECK(film["at"] == 5);
		CHECK(stateOf(own)["filmValue"] == 5);
	}
}

TEST_CASE("history film: a change the app asks for while the film stands stays shown, until the film moves") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		affresco::Application app({nullptr, true});
		json document = json::parse(filmScreen);
		// A past version only shows: the app asks from the person's own input, here F5 for the fifth commit
		document["actions"]["review"] =
		    json::array({{{"call", "changes.open"}, {"with", {{"commit", "{{history[4].id}}"}}}}});
		document["keys"] = {{"f5", "review"}};
		Screen screen = Screen::fromString(document.dump(), {});
		affresco::Window& window = screen.createWindow(app);
		const host::ChangesWindow changes(app, screen, window, changesScreen(notation), {});
		const std::vector<std::string> ids = commitFive(screen);
		Screen& own = openChanges(window, changes);

		scrubTo(own, window, 1.0);
		REQUIRE(stateOf(own)["view"]["commit"] == ids[1]);
		affresco::KeyEvent press;
		press.key = affresco::Key::F5;
		press.action = affresco::Action::Press;
		window.routeKey(press);
		filmOf(own, window);
		CHECK(stateOf(own)["view"]["commit"] == ids[4]);
		filmOf(own, window); // the half-second refresh, again: the film hasn't moved
		CHECK(stateOf(own)["view"]["commit"] == ids[4]);

		scrubTo(own, window, 2.0); // the film moves: the list follows it again
		CHECK(stateOf(own)["view"]["commit"] == ids[2]);
		own.runAction("changes.backToNow", window.root());
	}
}

TEST_CASE("history film: the arrow keys step one commit, and Escape goes back to now") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		affresco::Application app({nullptr, true});
		Screen screen = Screen::fromString(filmScreen, {});
		affresco::Window& window = screen.createWindow(app);
		const host::ChangesWindow changes(app, screen, window, changesScreen(notation), {});
		const std::vector<std::string> ids = commitFive(screen);
		Screen& own = openChanges(window, changes);
		layOut(own);
		REQUIRE(own.find("changesFilmSlider") != nullptr);

		pressOnSlider(own, affresco::Key::Right); // at now, nothing after
		CHECK_FALSE(screen.previewedCommit());
		pressOnSlider(own, affresco::Key::Left);
		json film = stateOf(own)["list"]["film"];
		CHECK(film["at"] == 4);
		CHECK(film["t"] == 0);
		pressOnSlider(own, affresco::Key::Left);
		pressOnSlider(own, affresco::Key::Left);
		film = stateOf(own)["list"]["film"];
		CHECK(film["at"] == 2);
		CHECK(film["t"] == 0);
		CHECK(film["commit"]["id"] == ids[2]);
		pressOnSlider(own, affresco::Key::Right);
		CHECK(stateOf(own)["list"]["film"]["at"] == 3);

		scrubTo(own, window, 1.5); // between two commits: a key goes to the next whole one
		pressOnSlider(own, affresco::Key::Right);
		CHECK(stateOf(own)["list"]["film"]["at"] == 2);
		scrubTo(own, window, 1.5);
		pressOnSlider(own, affresco::Key::Left);
		CHECK(stateOf(own)["list"]["film"]["at"] == 1);

		pressOnSlider(own, affresco::Key::Escape);
		CHECK_FALSE(screen.previewedCommit());
		CHECK(stateOf(own)["list"]["film"]["active"] == false);
	}
}

TEST_CASE("history film: Play runs to now on the window's clock and stops; Pause stops where it is") {
	affresco::detail::ManualClock clock;
	affresco::Application app({&clock, true});
	Screen screen = Screen::fromString(filmScreen, {});
	affresco::Window& window = screen.createWindow(app);
	const host::ChangesWindow changes(app, screen, window, changesScreen("lisp"), {});
	const std::vector<std::string> ids = commitFive(screen);
	Screen& own = openChanges(window, changes);
	const affresco::MorphTiming timing = window.morph().timing();

	own.runAction("changes.togglePlay", window.root()); // from the oldest commit: its step to the next
	CHECK(stateOf(own)["list"]["film"]["playing"] == true);
	CHECK(screen.previewedCommit() == ids[1]);
	std::vector<std::optional<std::string>> shown;
	for(int step = 0; step < 5; ++step) {
		clock.advance(600.0); // 10 s over 5 commits, at most 600 ms each
		window.render();
		shown.push_back(screen.previewedCommit());
	}
	const std::vector<std::optional<std::string>> expected{ids[2], ids[3], ids[4], ids[5], std::nullopt};
	CHECK(shown == expected); // one commit a step, and at now the film ends
	json film = filmOf(own, window);
	CHECK(film["playing"] == false);
	CHECK(film["active"] == false);
	CHECK(window.morph().timing().ms == timing.ms); // the window's own timing back
	clock.advance(10'000.0);                        // its timer stopped: nothing more happens
	window.render();
	CHECK_FALSE(screen.previewedCommit());

	own.runAction("changes.togglePlay", window.root()); // again, from the oldest; paused on its way
	clock.advance(600.0);
	window.render();
	REQUIRE(screen.previewedCommit() == ids[2]);
	own.runAction("changes.togglePlay", window.root());
	film = stateOf(own)["filmAnswer"];
	CHECK(film["playing"] == false);
	CHECK(film["active"] == true);
	CHECK(film["at"] == 2);
	CHECK(film["commit"]["id"] == ids[2]);
	clock.advance(10'000.0);
	window.render();
	CHECK(screen.previewedCommit() == ids[2]); // it stays where it paused
	CHECK(window.morph().timing().ms == timing.ms);
	own.runAction("changes.backToNow", window.root());
	CHECK_FALSE(screen.previewedCommit());
}

TEST_CASE("history film: Restore brings the version shown back, as the person's change; now can't be restored") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		affresco::Application app({nullptr, true});
		Screen screen = Screen::fromString(filmScreen, {});
		affresco::Window& window = screen.createWindow(app);
		const host::ChangesWindow changes(app, screen, window, changesScreen(notation), {});
		const std::vector<std::string> ids = commitFive(screen);
		Screen& own = openChanges(window, changes);

		scrubTo(own, window, 99.0); // now, shown: nothing to restore
		own.runAction("changes.restoreShown", window.root());
		CHECK(stateOf(own)["message"] == "this is the version shown now");
		CHECK(screen.versions().log().size() == 6);

		scrubTo(own, window, 1.0);
		REQUIRE(stateOf(own)["list"]["film"]["commit"]["id"] == ids[1]);
		own.runAction("changes.restoreShown", window.root());
		CHECK_FALSE(screen.previewedCommit()); // the film ends, on now
		REQUIRE(screen.versions().log().size() == 7);
		CHECK(screen.versions().head().author == affresco::vcs::Repository::personChannel);
		const json document = json::parse(screen.documentJson());
		CHECK(document["root"]["children"][1]["text"] == "Step 2");
		CHECK(document["root"]["children"][0]["width"] == 80);
		CHECK(stateOf(own)["list"]["film"]["total"] == 7);
	}
}

TEST_CASE("history film: a scrub shows the step's commit, settled, as the app that commit built; now is now again") {
	affresco::Application app({nullptr, true});
	Screen screen = Screen::fromString(filmScreen, {});
	affresco::Window& window = screen.createWindow(app);
	const host::ChangesWindow changes(app, screen, window, changesScreen("json"), {});
	const std::vector<std::string> ids = commitFive(screen);
	Screen& own = openChanges(window, changes);
	const std::vector<std::uint8_t> now = affresco::detail::drawFromScratch(window, 1.0f);
	REQUIRE_FALSE(now.empty());

	for(int at = 0; at < 5; ++at) {
		CAPTURE(at);
		scrubTo(own, window, at + 0.5);
		const std::vector<std::uint8_t> settled = affresco::detail::drawFromScratch(window, 1.0f);
		CHECK(settled == pictureOf(app, screen, ids[static_cast<std::size_t>(at) + 1])); // where the step goes
		CHECK(settled != pictureOf(app, screen, ids[static_cast<std::size_t>(at)]));
	}
	scrubTo(own, window, 5.0);
	CHECK(affresco::detail::drawFromScratch(window, 1.0f) == now); // the last commit is the app as it is
	scrubTo(own, window, 0.0);
	own.runAction("changes.backToNow", window.root());
	CHECK(affresco::detail::drawFromScratch(window, 1.0f) == now);
}

TEST_CASE("history film: a step is a morph held at its progress; once the film ends, a change morphs on the clock") {
	affresco::detail::ManualClock clock;
	affresco::Application app({&clock, true});
	Screen screen = Screen::fromString(filmScreen, {});
	affresco::Window& window = screen.createWindow(app);
	window.morph().setEnabled(true);
	const host::ChangesWindow changes(app, screen, window, changesScreen("json"), {});
	commitFive(screen);
	Screen& own = openChanges(window, changes);
	window.render();

	const auto barWidth = [&] { // as drawn: the bar's own box while it resizes
		const affresco::Panel* bar = screen.find("bar");
		REQUIRE(bar != nullptr);
		return bar->presentation().box ? bar->presentation().box->width() : bar->frame().width();
	};
	scrubTo(own, window, 1.0); // on the second commit (a bar 80 wide): shown settled, no step held
	CHECK_FALSE(window.morph().running());
	CHECK(barWidth() == doctest::Approx(80.0f));
	scrubTo(own, window, 1.25); // the step from it to the third (120), a quarter of the way
	REQUIRE(window.morph().running());
	CHECK(barWidth() > 80.0f);
	const std::uint64_t morphs = window.morph().statistics().morphs;
	scrubTo(own, window, 1.5); // the same step, further: the same morph, not a new one
	CHECK(window.morph().statistics().morphs == morphs);
	const float halfway = barWidth();
	CHECK(halfway > 80.0f);
	clock.advance(10'000.0); // held: the clock doesn't move it
	window.render();
	CHECK(window.morph().running());
	CHECK(barWidth() == doctest::Approx(halfway));
	scrubTo(own, window, 1.9999); // at its end, as the next commit is drawn settled
	CHECK(barWidth() == doctest::Approx(120.0f).epsilon(0.001));
	scrubTo(own, window, 5.0); // now, settled
	window.render();
	CHECK_FALSE(window.morph().running());
	scrubTo(own, window, 2.5);
	own.runAction("changes.backToNow", window.root());
	CHECK_FALSE(window.morph().running());

	affresco::Panel* bar = screen.find("bar");
	REQUIRE(bar != nullptr);
	window.morph().capture(affresco::MorphCause::Revision); // a change after the film: not held
	bar->setPosition(affresco::px(120.0f), affresco::px(0.0f));
	window.render();
	REQUIRE(window.morph().running());
	clock.advance(5'000.0);
	window.render();
	CHECK_FALSE(window.morph().running()); // it ran on the clock and settled
}

TEST_CASE("history film: a held step drawn at its start is the commit before, and at its end the commit after") {
	affresco::detail::ManualClock clock;
	affresco::Application app({&clock, true});
	Screen screen = Screen::fromString(filmScreen, {});
	affresco::Window& window = screen.createWindow(app);
	window.morph().setEnabled(true);
	const host::ChangesWindow changes(app, screen, window, changesScreen("json"), {});
	const std::vector<std::string> ids = commitFive(screen);
	Screen& own = openChanges(window, changes);
	window.render();

	for(int at = 0; at < 5; ++at) {
		CAPTURE(at);
		const std::size_t place = static_cast<std::size_t>(at);
		const std::vector<std::uint8_t> before = pictureOf(app, screen, ids[place]);
		const std::vector<std::uint8_t> after = pictureOf(app, screen, ids[place + 1]);
		REQUIRE(before != after);
		scrubTo(own, window, at); // on the commit: shown settled, as that commit built it
		CHECK_FALSE(window.morph().running());
		CHECK(affresco::detail::drawFromScratch(window, 1.0f, true) == before);
		scrubTo(own, window, at + 0.5); // the step from it to the next, held halfway
		REQUIRE(window.morph().running());
		window.morph().setProgress(0.0); // the step's own start
		CHECK(affresco::detail::drawFromScratch(window, 1.0f, true) == before);
		// The strip's thumb never sends 1 (the next commit's place is a step of its own): the morph's own end
		window.morph().setProgress(1.0);
		CHECK(affresco::detail::drawFromScratch(window, 1.0f, true) == after);
		CHECK(affresco::detail::drawFromScratch(window, 1.0f) == after); // settled, the step's target
	}
	own.runAction("changes.backToNow", window.root());
}
