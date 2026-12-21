/// @file
/// Drops with momentum (format::Events with Window::carry()), on a small board in both notations
/// (tests/unit/fixtures/flick, whose cards' drag has momentum on the gentle spring): a part without momentum (the same
/// board, its drag's momentum taken out) drags and drops as it always has, with no carry and no morph of its own; a
/// part with momentum is carried, a slow drop lands under the pointer and flies there, a flick lands in the column its path reaches with
/// `event.flick` and `event.at`, a flick past every column springs home with no event, and Escape cancels a carried
/// drag. The scenario player's timed `drag` (`ms`, `hold`) plays the same flick.

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/automation/Scenarios.hpp>
#include <affresco/lisp/Document.hpp>

#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using affresco::Action;
using affresco::json;
using affresco::Key;
using affresco::MouseButton;
using affresco::Panel;
using affresco::Vec2;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// The board's two notations: its file's last extension.
constexpr std::array<std::string_view, 2> notations{"json", "lisp"};

/// The board's folder.
/// @return It.
std::filesystem::path boardFolder() {
	return std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY).parent_path() / "tests" / "unit" / "fixtures" / "flick";
}

/// The board's screen, as its file has it or with its cards' momentum taken out.
/// @param notation "json" or "lisp".
/// @param momentum Whether the cards keep their momentum.
/// @return The screen, not built.
affresco::Screen boardOf(std::string_view notation, bool momentum) {
	const std::filesystem::path file = boardFolder() / ("board.screen." + std::string(notation));
	if(momentum) return affresco::Screen::fromFile(file);
	std::ifstream in(file);
	std::stringstream read;
	read << in.rdbuf();
	std::string text = read.str();
	if(notation == "lisp") {
		const std::string_view written = " :momentum true :spring gentle";
		const std::size_t at = text.find(written);
		REQUIRE(at != std::string::npos);
		text.erase(at, written.size());
		return affresco::Screen::fromString(affresco::lisp::jsonText(text, file.filename().string()));
	}
	json document = json::parse(text);
	json& drag = document.at(json::json_pointer("/root/children/0/children/0/children/0/drag"));
	REQUIRE(drag.erase("momentum") == 1U);
	REQUIRE(drag.erase("spring") == 1U);
	return affresco::Screen::fromString(document.dump());
}

/// How a drag is played: the player's `drag` step, by hand.
struct Stroke {
	Vec2 from;        ///< Where it presses.
	Vec2 to;          ///< Where it lets go.
	double ms = 0.0;  ///< How long the moves take, spread over them; 0 for no time (an untimed drag).
	int moves = 4;    ///< How many moves.
	double hold = 0.0; ///< How long it stays still before the release.
};

/// The board, built in a headless window on a clock the test moves.
struct Board {
	ManualClock clock;                                                                ///< The window's time.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(480, 300, clock); ///< The board's window.
	affresco::Screen screen;                                                          ///< The board.
	std::vector<std::string> errors;                                                  ///< What onError reported.

	/// Builds the board.
	/// @param notation "json" or "lisp".
	/// @param momentum Whether its cards keep their momentum; without, their drag is a plain one.
	explicit Board(std::string_view notation, bool momentum = true) : screen(boardOf(notation, momentum)) {
		static_cast<void>(screen.onError([this](const std::string& message) { errors.push_back(message); }));
		screen.build(*window);
		window->morph().setEnabled(true); // off in hidden windows: a Drop morph is what these tests look for
		settle(100.0);
	}

	/// Moves the clock on, a frame at a time, letting what is due happen and drawing.
	/// @param milliseconds How long.
	void settle(double milliseconds) {
		const int frames = static_cast<int>(std::ceil(milliseconds / 16.0));
		for(int frame = 0; frame < frames; ++frame) {
			clock.advance(16.0);
			window->runDeferredTasks();
			window->render();
		}
	}

	/// A column of the board.
	/// @param index 0 to 2.
	/// @return It.
	[[nodiscard]] Panel& column(std::size_t index) const {
		Panel* board = window->root().findById("board");
		REQUIRE(board);
		REQUIRE(index < board->children().size());
		return *board->children()[index];
	}

	/// The cards of a column, in order.
	/// @param index 0 to 2.
	/// @return How many it holds.
	[[nodiscard]] std::size_t cardsIn(std::size_t index) const { return column(index).children().size(); }

	/// The board's state, read back.
	/// @return It.
	[[nodiscard]] json state() const { return json::parse(screen.stateJson()); }

	/// Plays a drag as the scenario player does: a press, the moves with the clock moving on before each when
	/// timed, a hold, a release.
	/// @param stroke The drag.
	void drag(const Stroke& stroke) {
		window->routeMouseMove(stroke.from);
		window->routeMouseButton({MouseButton::Left, Action::Press, {}, stroke.from});
		for(int i = 1; i <= stroke.moves; ++i) {
			if(stroke.ms > 0.0) advance(stroke.ms / stroke.moves);
			const float along = static_cast<float>(i) / static_cast<float>(stroke.moves);
			window->routeMouseMove({stroke.from.x + (stroke.to.x - stroke.from.x) * along,
			                        stroke.from.y + (stroke.to.y - stroke.from.y) * along});
		}
		if(stroke.hold > 0.0) advance(stroke.hold);
		window->routeMouseButton({MouseButton::Left, Action::Release, {}, stroke.to});
	}

	/// Moves the clock on by one step and draws, as the player's `wait` does.
	/// @param milliseconds How long.
	void advance(double milliseconds) {
		clock.advance(milliseconds);
		window->render();
	}
};

/// The centre of a panel, in the window.
/// @param panel The panel.
/// @return Its centre.
Vec2 centre(const Panel& panel) {
	const affresco::Rect bounds = panel.screenBounds();
	return {(bounds.left + bounds.right) / 2.0f, (bounds.top + bounds.bottom) / 2.0f};
}

} // namespace

TEST_CASE("flick: the board is the same in both notations") {
	for(const std::string_view notation : notations) {
		CAPTURE(notation);
		const Board board(notation);
		CHECK(board.errors.empty());
		CHECK(board.cardsIn(0) == 2U);
		CHECK(board.column(1).screenBounds().left == doctest::Approx(120.0));
		CHECK(board.column(2).screenBounds().right == doctest::Approx(340.0));
		CHECK(board.column(0).screenBounds().bottom == doctest::Approx(140.0)); // empty below and to the right
	}
}

TEST_CASE("flick: a part without momentum drags and drops as it always has") {
	for(const std::string_view notation : notations) {
		CAPTURE(notation);
		for(const double ms : {0.0, 40.0}) { // untimed, and fast enough to be a flick if it were carried
			CAPTURE(ms);
			Board board(notation, false);
			REQUIRE(board.column(0).children().front()->momentum() == nullptr);
			board.window->carry().resetStatistics();
			board.window->morph().resetStatistics();
			board.drag({centre(*board.column(0).children().front()), centre(board.column(1)), ms, 8});
			const json state = board.state();
			CHECK(state["drops"] == 1);
			CHECK(state["to"] == 1);
			CHECK(state["flick"] == "none"); // no event.flick
			CHECK(state["at"].is_null());    // no event.at
			CHECK(board.cardsIn(1) == 1U);
			CHECK(board.window->carry().statistics().carries == 0U);
			CHECK(board.window->morph().statistics().morphs == 0U); // the app's own change doesn't animate
			CHECK(board.errors.empty());
		}
	}
}

TEST_CASE("flick: a slow drop of a part with momentum lands under the pointer and flies there") {
	for(const std::string_view notation : notations) {
		CAPTURE(notation);
		Board board(notation);
		board.window->carry().resetStatistics();
		board.window->morph().resetStatistics();
		board.drag({centre(*board.column(0).children().front()), centre(board.column(1)), 400.0, 20, 200.0});
		const json state = board.state();
		CHECK(state["drops"] == 1);
		CHECK(state["to"] == 1);
		CHECK(state["flick"] == "none");
		CHECK(board.cardsIn(1) == 1U);
		const affresco::CarryStatistics& carry = board.window->carry().statistics();
		CHECK(carry.carries == 1U);
		CHECK(carry.flicks == 0U);
		board.settle(16.0); // the Drop morph starts at the layout after the drop's change
		CHECK(board.window->morph().statistics().morphs == 1U); // the Drop morph, whatever the parts' policies
		CHECK(board.window->morph().statistics().flights >= 1U);
		board.settle(2500.0); // a spring ends within 2,000 ms
		CHECK_FALSE(board.window->morph().running());
		CHECK_FALSE(board.window->carry().carrying());
	}
}

TEST_CASE("flick: a flick lands in the column its path reaches, with event.flick and event.at") {
	for(const std::string_view notation : notations) {
		CAPTURE(notation);
		Board board(notation);
		board.window->carry().resetStatistics();
		// Let go fast in the gap between the first two columns: no target is under the pointer, so only the throw
		// reaches the second column. 55 units in 50 ms is 1,100 a second: on the gentle spring (friction 0.65, 5,900
		// units/s²) it lands about 103 further, at x 208, inside the second column (120 to 220)
		const Vec2 from = centre(*board.column(0).children().front());
		board.drag({from, {105.0f, from.y}, 50.0, 8});
		const json state = board.state();
		CHECK(board.window->carry().statistics().flicks == 1U);
		CHECK(state["drops"] == 1);
		CHECK(state["to"] == 1);
		CHECK(state["flick"] == true);
		REQUIRE(state["at"].is_object()); // where the pointer let go, in the window
		CHECK(state["at"]["x"].get<double>() == doctest::Approx(105.0));
		CHECK(state["at"]["y"].get<double>() == doctest::Approx(from.y));
		CHECK(board.cardsIn(1) == 1U);
		CHECK(board.window->morph().statistics().morphs >= 1U);
	}
}

TEST_CASE("flick: a flick past every column springs home, and nothing runs") {
	for(const std::string_view notation : notations) {
		CAPTURE(notation);
		Board board(notation);
		board.window->carry().resetStatistics();
		const Vec2 from = centre(*board.column(0).children().front());
		// Slowly out of the board into the empty corner, then thrown further away from every column
		board.window->routeMouseMove(from);
		board.window->routeMouseButton({MouseButton::Left, Action::Press, {}, from});
		for(int i = 1; i <= 10; ++i) {
			board.advance(30.0);
			board.window->routeMouseMove({from.x + 35.0f * static_cast<float>(i), from.y + 18.0f * static_cast<float>(i)});
		}
		board.advance(200.0); // still: what follows is the throw alone
		for(int i = 1; i <= 4; ++i) {
			board.advance(5.0);
			board.window->routeMouseMove({400.0f + 10.0f * static_cast<float>(i), 205.0f + 10.0f * static_cast<float>(i)});
		}
		board.window->routeMouseButton({MouseButton::Left, Action::Release, {}, {440.0f, 245.0f}});
		CHECK(board.window->carry().statistics().flicks == 1U);
		CHECK(board.state()["drops"] == 0);
		CHECK(board.cardsIn(0) == 2U);
		board.settle(2500.0);
		CHECK_FALSE(board.window->carry().carrying());
		CHECK(board.errors.empty());
	}
}

TEST_CASE("flick: Escape cancels a carried drag: no drop and no click, and the next drag drops") {
	Board board("json");
	const Vec2 from = centre(*board.column(0).children().front());
	const Vec2 to = centre(board.column(1));
	board.window->routeMouseMove(from);
	board.window->routeMouseButton({MouseButton::Left, Action::Press, {}, from});
	for(int i = 1; i <= 4; ++i) {
		board.advance(20.0);
		board.window->routeMouseMove({from.x + (to.x - from.x) * static_cast<float>(i) / 4.0f, from.y});
	}
	REQUIRE(board.window->carry().carrying());
	board.window->routeKey({Key::Escape, 0, Action::Press, {}});
	board.window->routeKey({Key::Escape, 0, Action::Release, {}});
	CHECK_FALSE(board.window->carry().carrying());
	board.window->routeMouseButton({MouseButton::Left, Action::Release, {}, to});
	CHECK(board.state()["drops"] == 0);
	CHECK(board.cardsIn(0) == 2U);
	board.settle(100.0);
	board.drag({from, to, 400.0, 20, 200.0});
	CHECK(board.state()["drops"] == 1);
}

TEST_CASE("flick: the player's timed drag throws a card, and its untimed drag drops it as before") {
	const std::filesystem::path folder = boardFolder();
	const affresco::automation::ScenarioFile file = affresco::automation::ScenarioFile::parse(R"({"version": 2,
		"screen": "board.screen.json",
		"scenarios": [
			{ "name": "untimed", "steps": [ { "drag": "#card", "to": [170, 70] },
				{ "expect": { "state": "drops", "is": 1 } }, { "expect": { "state": "flick", "is": "none" } } ] },
			{ "name": "thrown", "steps": [ { "drag": "#card", "to": [105, 25], "moves": 8, "ms": 50 },
				{ "expect": { "state": "to", "is": 1 } }, { "expect": { "state": "flick", "is": true } } ] },
			{ "name": "held", "steps": [ { "drag": "#card", "to": [105, 25], "moves": 8, "ms": 40, "hold": 300 },
				{ "expect": { "state": "drops", "is": 0 } } ] }
		]})",
	                                                                      folder / "board.scenarios.json");
	affresco::automation::Options options;
	options.pictures = false;
	const affresco::automation::Report report = affresco::automation::run(file, options);
	for(const affresco::automation::ScenarioResult& result : report.scenarios) {
		std::string problems; // what failed, shown with the check
		for(const affresco::automation::Failure& failure : result.failures) problems += failure.problem + "; ";
		CAPTURE(result.name);
		CAPTURE(problems);
		CHECK(result.passed());
	}
	CHECK(report.passed() == 3U);
}

TEST_CASE("flick: the scenario reader checks a drag's ms and hold") {
	const auto read = [](std::string_view step) {
		return affresco::automation::ScenarioFile::parse(R"({"version": 2, "screen": "board.screen.json", "scenarios": [
			{ "name": "one", "steps": [)" + std::string(step) + "] }]}",
		                                       boardFolder() / "board.scenarios.json");
	};
	CHECK_NOTHROW(static_cast<void>(read(R"({ "drag": "#card", "to": "#column", "ms": 0, "hold": 10000 })")));
	CHECK_NOTHROW(static_cast<void>(read(R"({ "drag": "#card", "to": "#column", "ms": 250.5 })")));
	for(const std::string_view wrong : {R"({ "drag": "#card", "to": "#column", "ms": -1 })",
	                                    R"({ "drag": "#card", "to": "#column", "ms": 10001 })",
	                                    R"({ "drag": "#card", "to": "#column", "hold": "long" })",
	                                    R"({ "drag": "#card", "to": "#column", "hold": 20000 })"}) {
		CAPTURE(wrong);
		CHECK_THROWS_WITH_AS(static_cast<void>(read(wrong)), doctest::Contains("expected milliseconds from 0 to 10000"),
		                     affresco::DocumentError);
	}
}
