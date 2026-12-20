/// @file
/// An idle app with a portal open is as idle as without it: over two seconds with nothing changing, neither the
/// app's window nor the portal's draws a frame, the screen runs no update, and the event loop turns only to quit,
/// as it does with no portal (counted the same way on the same screen, before the portal opens). The same after a
/// change both windows show has been drawn. Counts, not a stopwatch, so the machine's load does not change the verdict.

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <thread>

namespace {

/// A screen with nothing that changes by itself (no timer, no animation): a card reading the state, and a keyed
/// list whose rows can be cut out.
constexpr const char* quietScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"window": { "title": "portal idle", "width": 320, "height": 200 },
	"state": { "count": 1, "items": [ { "id": "a", "name": "Alpha" }, { "id": "b", "name": "Beta" } ] },
	"actions": { "add": [ { "set": "state.count", "to": "{{state.count + 1}}" } ] },
	"root": { "id": "root", "color": "#f8fafc", "children": [ { "id": "page", "type": "column", "fill": true, "padding": 8, "gap": 8, "children": [
		{ "id": "card", "type": "panel", "width": 160, "height": 48, "radius": 8, "color": "#6366f1", "children": [
			{ "type": "label", "text": "Count {{state.count}}", "x": 10, "y": 12, "width": 140, "height": 20 }
		] },
		{ "id": "row", "type": "row", "width": 160, "height": 24,
		  "repeat": { "for": "item", "in": "state.items", "key": "{{item.id}}" }, "children": [
			{ "type": "label", "text": "{{item.name}} {{state.count}}", "width": 150, "height": 16 }
		] }
	] } ] }
})json";

/// Runs the event loop for some real time: a thread posts quit() at its end, as the idle benchmark does.
/// @param app The application.
/// @param time How long.
void runFor(affresco::Application& app, std::chrono::milliseconds time) {
	const std::jthread stopper([&app, time] {
		std::this_thread::sleep_for(time);
		app.post([&app] { app.quit(); });
	});
	app.run();
}

/// What an idle stretch is judged by.
struct Counts {
	std::uint64_t updates = 0;      ///< The screen's updates (format::UpdateStatistics::updates).
	std::uint64_t frames = 0;       ///< The app's window's frames drawn.
	std::uint64_t portalFrames = 0; ///< The portal's window's frames drawn (0 without one).
	std::uint64_t turns = 0;        ///< The event loop's turns.
	std::uint64_t timers = 0;       ///< Of those, the turns a due timer ended.
};

/// The counts now.
/// @param app The application.
/// @param screen The screen.
/// @param window Its window.
/// @param portal The portal's window, if one is open.
/// @return They.
Counts countsOf(const affresco::Application& app, const affresco::Screen& screen, const affresco::Window& window,
                const affresco::Window* portal) {
	return {screen.lastUpdate().updates, window.frameStatistics().frames,
	        portal ? portal->frameStatistics().frames : 0u, app.turns(), app.turns(affresco::Application::Wake::Timer)};
}

/// What changed between two counts.
/// @param before The first.
/// @param after The later.
/// @return after - before, member by member.
Counts operator-(const Counts& after, const Counts& before) {
	return {after.updates - before.updates, after.frames - before.frames, after.portalFrames - before.portalFrames,
	        after.turns - before.turns, after.timers - before.timers};
}

/// Runs the event loop until two quarter seconds in a row turn it only for the quit, for at most ten seconds: the
/// first frames, and what the system sends a new window, have come.
/// @param app The application.
void settle(affresco::Application& app) {
	for(int slice = 0, quiet = 0; slice < 40 && quiet < 2; ++slice) {
		const std::uint64_t turns = app.turns();
		runFor(app, std::chrono::milliseconds(250));
		quiet = app.turns() - turns == 1u ? quiet + 1 : 0;
	}
}

/// Two idle seconds' counts.
/// @param app The application.
/// @param screen The screen.
/// @param window Its window.
/// @param portal The portal's window, if one is open.
/// @return What they changed.
Counts idleTwoSeconds(affresco::Application& app, const affresco::Screen& screen, const affresco::Window& window,
                      const affresco::Window* portal) {
	settle(app);
	const Counts before = countsOf(app, screen, window, portal);
	runFor(app, std::chrono::seconds(2));
	return countsOf(app, screen, window, portal) - before;
}

/// Checks two idle seconds with a portal open against two without: nothing drawn or worked out, and no turn of the
/// event loop beyond the quit's, as without.
/// @param with With the portal.
/// @param without Without.
void checkAsIdle(const Counts& with, const Counts& without) {
	CHECK(with.updates == 0u);
	CHECK(with.frames == 0u);
	CHECK(with.portalFrames == 0u);
	CHECK(with.timers == without.timers);
	CHECK(with.turns == without.turns);
	CHECK(with.turns == 1u); // the quit's only: the document sets no timer
}

} // namespace

TEST_CASE("portal idle: with a part or a row cut out and nothing changing, no frame, no update and no timer wake") {
	for(const char* part : {"card", "row"}) {
		CAPTURE(part);
		affresco::Application app({nullptr, true}); // hidden windows
		affresco::Screen screen = affresco::Screen::fromString(quietScreen);
		affresco::Window& window = screen.createWindow(app);
		const Counts without = idleTwoSeconds(app, screen, window, nullptr);
		CHECK(without.turns == 1u);

		affresco::Window& portal =
		    app.createWindow(part, 160, 48, window, affresco::WindowOptions{.decorated = false, .focusOnShow = false});
		const affresco::json item = std::string(part) == "row" ? affresco::json("b") : affresco::json();
		const std::optional<affresco::format::PortalId> id =
		    screen.openPortal({std::string("#") + part, item, {160.0f, 48.0f}}, portal);
		INFO(screen.portalError());
		REQUIRE(id);
		checkAsIdle(idleTwoSeconds(app, screen, window, &portal), without);

		// A change both windows show is drawn once in each, then the app is idle again
		const Counts beforeChange = countsOf(app, screen, window, &portal);
		screen.runAction("add", window.root());
		settle(app);
		const Counts change = countsOf(app, screen, window, &portal) - beforeChange;
		CHECK(change.updates >= 1u);
		CHECK(change.frames >= 1u);
		CHECK(change.portalFrames >= 1u);
		checkAsIdle(idleTwoSeconds(app, screen, window, &portal), without);

		screen.closePortal(id.value_or(0));
		app.destroyWindow(portal);
	}
}
