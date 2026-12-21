/// @file
/// Materials and weight leave a window idle once they settle: after a carry, a flick and a spring have run out, with
/// glass and paper on screen and nothing changing, the window keeps no timer, draws no frame and its event loop turns
/// only to quit. Counts, not a stopwatch, so the machine's load doesn't change the verdict.

#include "Headless.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>

namespace {

using affresco::json;

/// A board of two cards and a glass menu over them, the menu holding a smaller glass part, with no timer of its own.
constexpr const char* boardScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"window": { "width": 320, "height": 200 },
	"root": { "id": "root", "color": "#f1f5f9", "children": [
		{ "id": "card", "x": 20, "y": 20, "width": 80, "height": 40, "color": "#6366f1", "radius": 6 },
		{ "id": "other", "x": 20, "y": 80, "width": 80, "height": 40, "color": "#22c55e", "radius": 6 },
		{ "id": "menu", "x": 150, "y": 30, "width": 140, "height": 120, "radius": 10, "children": [
			{ "type": "label", "text": "Menu" },
			{ "id": "inner", "x": 10, "y": 50, "width": 100, "height": 40, "radius": 6 }
		] }
	] }
})json";

/// The glass the menus are made of.
constexpr affresco::MaterialLook glass{.kind = affresco::MaterialKind::Glass, .blur = 24.0f, .rim = 0.5f};

/// The board with its materials written in, for a format that reads them: the cards of a heavy paper, the menu of
/// glass.
/// @return The document.
std::string boardWithMaterials() {
	json document = json::parse(boardScreen);
	document["materials"] = {{"heavy", {{"base", "card"}, {"mass", 2.0}, {"bounce", 0.3}}}};
	json& children = document["root"]["children"];
	children[0]["material"] = children[1]["material"] = "heavy";
	children[2]["material"] = "glass";
	children[2]["children"][1]["material"] = "frost";
	return document.dump();
}

/// The board as this build reads it: with its materials in the document if the format takes them, else plain (its
/// materials are then set on the parts: withLooks()).
/// @return The document, and whether it holds its materials.
std::pair<std::string, bool> board() {
	const affresco::detail::ManualClock clock;
	const std::unique_ptr<affresco::Window> window = affresco::detail::createHeadlessWindow(64, 64, clock);
	try {
		affresco::Screen::fromString(boardWithMaterials()).build(*window);
		return {boardWithMaterials(), true};
	} catch(const affresco::DocumentError&) {
		return {boardScreen, false}; // the format doesn't read materials yet
	}
}

/// Sets the board's materials and weights on its parts, unless the document holds them, and turns Morph on.
/// @param screen The board.
/// @param window Its window.
/// @param inDocument Whether the document holds its materials.
void withLooks(affresco::Screen& screen, affresco::Window& window, bool inDocument) {
	window.morph().setEnabled(true); // springs run through Morph
	if(inDocument) return;
	for(const char* id : {"card", "other"}) {
		REQUIRE(screen.find(id) != nullptr);
		screen.find(id)->setMaterial(affresco::MaterialLook{.kind = affresco::MaterialKind::Paper, .elevation = 8.0f});
		screen.find(id)->setWeight(affresco::Weight{.mass = 2.0f, .bounce = 0.3f});
	}
	screen.find("menu")->setMaterial(glass);
	screen.find("inner")->setMaterial(glass);
}

/// The middle of a part.
/// @param screen The screen.
/// @param id The part.
/// @return Its middle, in window units.
affresco::Vec2 middle(affresco::Screen& screen, const char* id) {
	const affresco::Rect bounds = screen.find(id)->screenBounds();
	return {(bounds.left + bounds.right) / 2.0f, (bounds.top + bounds.bottom) / 2.0f};
}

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

/// Runs the event loop until a fifth of a second turns it only for the timer that quits it, at most twenty times: what
/// the system sends a new window has come.
/// @param app The application.
/// @param window The window.
void settle(affresco::Application& app, affresco::Window& window) {
	for(int slice = 0; slice < 20; ++slice) {
		const std::uint64_t turns = app.turns();
		window.setTimer(200, [&app] { app.quit(); });
		app.run();
		if(app.turns() - turns == 1) return;
	}
}

/// Whether a window still has something running: a morph or spring, or a carry.
/// @param window The window.
/// @return true while it runs.
bool moving(const affresco::Window& window) { return window.morph().running() || window.carry().carrying(); }

} // namespace

// A carry steps on a timer and a spring on Morph's: once both have run out, the glass over the board draws nothing
// more and nothing wakes the window
TEST_CASE("pigments idle: after a carry, a flick and a spring settle, with glass on screen, a window draws nothing") {
	const auto [document, inDocument] = board();
	affresco::detail::ManualClock clock;
	const std::unique_ptr<affresco::Window> window = affresco::detail::createHeadlessWindow(320, 200, clock);
	affresco::Screen screen = affresco::Screen::fromString(document);
	screen.build(*window);
	withLooks(screen, *window, inDocument);
	window->render();
	const auto frame = [&](double ms) {
		clock.advance(ms);
		window->render();
	};

	affresco::Carry& carry = window->carry(); // a slow carry, then a flick: 40 units every 4 ms is 10,000 units/s
	carry.start(*screen.find("card"), middle(screen, "card"));
	for(int step = 1; step <= 10; ++step) {
		carry.move({60.0f + 8.0f * static_cast<float>(step), 40.0f + 4.0f * static_cast<float>(step)});
		frame(16.0);
	}
	const std::optional<affresco::CarryLanding> carried = carry.release({140.0f, 80.0f});
	carry.start(*screen.find("other"), middle(screen, "other"));
	for(int step = 1; step <= 4; ++step) {
		carry.move({60.0f + 40.0f * static_cast<float>(step), 100.0f});
		frame(4.0);
	}
	const std::optional<affresco::CarryLanding> flicked = carry.release({260.0f, 100.0f});
	if(flicked) CHECK(flicked->flick); // once the carry is built: far faster than a flick's 900 units/s
	const bool carriedFlicked = carried.has_value() && carried->flick;
	CHECK_FALSE(carriedFlicked);

	std::string error; // a spring: the heavy card moves, and Morph springs it
	REQUIRE(
	    screen.applyRevision(R"({"author": "user", "message": "Move the card", "set": { "#card/y": 140 }})", &error));
	frame(16.0); // the revision's frame: its morph starts here
	for(int run = 0; run < 250 && moving(*window); ++run) frame(16.0); // a spring ends within 2 s, the landing too
	REQUIRE_FALSE(moving(*window));

	frame(0.0);
	const std::uint64_t frames = window->frameStatistics().frames;
	for(int second = 0; second < 20; ++second) frame(100.0);
	CHECK_FALSE(window->secondsToNextTimer().has_value()); // no carry timer, no morph timer, and the board sets none
	CHECK(window->frameStatistics().frames == frames);
	CHECK(window->frameStatistics().backdropPasses <= affresco::materialLimits::maxBlurredGlassPerFrame);
}

// The same in a hidden window that draws, on the real event loop: the pointer carries and flicks a card, a revision
// springs one, and then an idle second turns the loop only for the quit
TEST_CASE("pigments idle: once they settle, an idle second with glass on screen wakes only to quit") {
	const auto [document, inDocument] = board();
	affresco::Application app({.clock = nullptr, .hiddenWindows = true});
	affresco::Screen screen = affresco::Screen::fromString(document);
	affresco::Window& window = screen.createWindow(app);
	withLooks(screen, window, inDocument);
	settle(app, window);

	const affresco::Vec2 card = middle(screen, "card");
	window.routeMouseMove(card);
	window.routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, {}, card});
	for(int step = 1; step <= 6; ++step) { // a carry through the pointer, a move a frame
		window.routeMouseMove({card.x + 10.0f * static_cast<float>(step), card.y + 5.0f * static_cast<float>(step)});
		runFor(app, std::chrono::milliseconds(16));
	}
	for(int step = 1; step <= 4; ++step) { // then a flick: as fast as the pointer gives its moves
		window.routeMouseMove({card.x + 60.0f + 40.0f * static_cast<float>(step), card.y + 30.0f});
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	const affresco::Vec2 landing{card.x + 220.0f, card.y + 30.0f};
	window.routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, {}, landing});

	std::string error;
	REQUIRE(
	    screen.applyRevision(R"({"author": "user", "message": "Move the card", "set": { "#other/x": 40 }})", &error));
	runFor(app, std::chrono::milliseconds(250)); // the revision's frame, where its morph starts
	for(int slice = 0; slice < 12 && moving(window); ++slice) runFor(app, std::chrono::milliseconds(250));
	REQUIRE_FALSE(moving(window)); // a spring ends within 2 s, the landing too
	settle(app, window);

	const std::uint64_t frames = window.frameStatistics().frames;
	const std::uint64_t turns = app.turns();
	const std::uint64_t timers = app.turns(affresco::Application::Wake::Timer);
	runFor(app, std::chrono::seconds(1));
	CHECK_FALSE(window.secondsToNextTimer().has_value()); // no carry or morph timer left, and the board sets none
	CHECK(window.frameStatistics().frames == frames);
	CHECK(app.turns() - turns == 1u); // the quit's turn only
	CHECK(app.turns(affresco::Application::Wake::Timer) == timers);
}
