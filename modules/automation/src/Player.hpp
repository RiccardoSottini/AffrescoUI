#pragma once

/// @file
/// detail::Player: plays a scenario's steps on a screen and its window, on a clock it moves by hand.

#include "affresco/automation/Scenarios.hpp"
#include "affresco/core/Channel.hpp"
#include "affresco/render/Geometry.hpp"
#include "affresco/render/Input.hpp"
#include "affresco/render/Touch.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace affresco {
class Panel;
class Screen;
class Window;
namespace detail {
class ManualClock;
}
} // namespace affresco

namespace affresco::automation::detail {

/// A step that can't be played (no such node to click, a revision refused): it ends the scenario.
class StepError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

/// The peers a scenario's `command` steps speak as: one channel per author's channel, connected to the screen
/// when a step first needs it, exactly as a peer on a socket would be. Declared before the screen, which keeps a
/// reference to each channel it was connected to. Main thread only.
class Peers {
public:
	/// Sends a message as an author's peer, and gives the screen's answer to it.
	/// @param screen The scenario's screen.
	/// @param author The author: its channel, then the name the peer gives itself ("agent/helper").
	/// @param message The message, without its "id" and "author".
	/// @return The answer with the message's id, or a "rejected" saying none came.
	[[nodiscard]] json ask(Screen& screen, std::string_view author, json message);

private:
	/// A channel kept in memory: what the screen sends the peer, kept until the next message.
	class Line final : public Channel {
	public:
		/// Keeps a message the screen sent.
		/// @param message The message.
		void send(std::string_view message) override { sent.emplace_back(message); }

		std::vector<std::string> sent; ///< What the screen sent since the last message, oldest first.
	};

	std::map<std::string, std::unique_ptr<Line>, std::less<>> lines_; ///< By channel.
	int nextId_ = 0;                                                  ///< The last message's id.
};

/// Where a scenario is played, and where its results go. The references must outlive the Player.
struct Stage {
	Screen& screen;                      ///< The screen, built into the window.
	Window& window;                      ///< Its window: headless, or hidden with OpenGL.
	affresco::detail::ManualClock& clock; ///< The window's clock.
	const Scenario& scenario;            ///< What is played.
	const Options& options;              ///< How.
	std::filesystem::path scratch;       ///< A folder of the run's own, for drawn frames.
	Peers& peers;                        ///< Who `command` steps run as; declared before the screen.
};

/// Plays a scenario's steps, one at a time, the way a person would give them: input through the window's route
/// methods, time through the manual clock. Main thread only.
class Player {
public:
	/// Prepares to play.
	/// @param stage Where; its references must outlive the player.
	/// @param result Receives the failures and pictures; must outlive the player.
	Player(Stage stage, ScenarioResult& result) : stage_(std::move(stage)), result_(result) {}
	/// Gives the window's file dialogs back to the OS, if choose() answered them.
	~Player();

	Player(const Player&) = delete;
	Player& operator=(const Player&) = delete;
	Player(Player&&) = delete;
	Player& operator=(Player&&) = delete;

	/// Plays every step, recording the expectations that fail; stops at a step that can't be played.
	void play();

private:
	/// Plays one step.
	/// @param step The step, checked when the file was read.
	/// @param number Its position, from 1.
	/// @throws StepError If it can't be played.
	void playStep(const json& step, std::size_t number);
	/// Plays the steps that move the pointer or press its buttons: move, click, rightClick, press, release,
	/// drag, stroke, scroll.
	/// @param step The step.
	/// @return Whether it was one of them.
	/// @throws StepError If a target isn't there.
	bool playPointer(const json& step);
	/// Presses or releases the modifier keys a pointer step holds (scenario "mods"), one key event each.
	/// @param mods The modifiers.
	/// @param action Press or Release.
	void holdModifiers(Mods mods, affresco::Action action);
	/// Plays a drag: press on a target, move to the other in steps, release. With "ms" the moves are spread over that
	/// long, the clock moving on (wait()) before each; "hold" waits that long, still, before the release.
	/// @param step The step.
	/// @throws StepError If a target isn't there.
	void drag(const json& step);
	/// Plays a stroke: press the left button at the first point, move through the others, release at the last.
	/// @param points The points, [[x, y], ...] in window units, at least two (checked when the file was read).
	/// @param mods The modifier keys the step holds.
	void stroke(const json& points, Mods mods);
	/// Plays the steps of a finger, tap, longPress, swipe and pinch, and device (TouchSteps.cpp).
	/// @param step The step.
	/// @return Whether it was one of them.
	/// @throws StepError If a target isn't there.
	bool playTouch(const json& step);
	/// Tells the window what a finger did, at the clock's time.
	/// @param finger The finger.
	/// @param phase What it did.
	/// @param position Where it is, in window units.
	void touch(std::int64_t finger, TouchPhase phase, Vec2 position);
	/// Plays a swipe: a finger lands on a target, rests ("rest"), goes "dx", "dy" over "ms", stays ("hold"), lifts.
	/// @param step The step.
	/// @throws StepError If the target isn't there.
	void swipe(const json& step);
	/// Plays a pinch: two fingers around a target end "factor" times as far apart, over "ms", their middle going "dx",
	/// "dy".
	/// @param step The step.
	/// @throws StepError If the target isn't there.
	void pinch(const json& step);
	/// Says what device the window is on, as its platform would.
	/// @param set { "pointer", "kind", "browser", "safeArea" }, each optional.
	void device(const json& set);
	/// Types text, a character at a time (UTF-8, by code point).
	/// @param text The text.
	void type(const std::string& text);
	/// Presses and releases a key.
	/// @param name The key, e.g. "cmd+z".
	void key(const std::string& name);
	/// Moves the clock forward, running the timers that come due in order, as real time would.
	/// @param milliseconds How long.
	/// @throws StepError If timers keep coming due without the time moving.
	void wait(double milliseconds);
	/// Copies a file of the scenario's screens folder (a fixture) into the run's own folder, for choose().
	/// @param from Its path, relative to that folder (checked by the scenario file's reader: no '..').
	/// @param name The name it takes in the run's own folder.
	/// @throws StepError If it isn't a file inside that folder (a link out of it, say), or can't be copied.
	void copyFixture(const std::string& from, const std::string& name);
	/// Answers the file dialogs that follow with a file in the run's own folder, as the person would choose it.
	/// @param step The step: choose, the file's name or null to cancel them; from, a fixture copied in as that name
	/// first (copyFixture()).
	void choose(const json& step);
	/// Runs a command as an author's peer would, or checks the verdict a run would meet (Commands.cpp).
	/// @param step `{"command", "with"?, "as"?, "verdict"?}`.
	/// @param number The step's position, from 1.
	/// @throws StepError If the command is refused, would wait, or fails.
	void command(const json& step, std::size_t number);
	/// Checks an expectation, and records it if it fails.
	/// @param expect The expectation.
	/// @param number The step's position, from 1.
	void expect(const json& expect, std::size_t number);
	/// Draws a picture and records it, and a failure if it differs.
	/// @param name The name in the step.
	/// @param capture true for capture, false for expect image.
	/// @param number The step's position, from 1.
	void picture(const std::string& name, bool capture, std::size_t number);

	/// Where a step points: [x, y], or the centre of the nth shown panel with an id.
	/// @param target The target.
	/// @param nth Which match of an id.
	/// @return The point, in window units.
	/// @throws StepError If no shown panel has that id.
	[[nodiscard]] Vec2 pointOf(const json& target, int nth);

	Stage stage_;            ///< Where it plays.
	ScenarioResult& result_; ///< What it records.
	std::string chosen_;     ///< The file the dialogs are answered with (choose()); empty to cancel them.
	bool answering_ = false; ///< Whether the window's dialogs are answered by choose().
};

/// Checks a state expectation.
/// @param screen The screen.
/// @param expect {"state": path, "is": value}.
/// @return The problem, or an empty string if it holds.
[[nodiscard]] std::string checkState(const Screen& screen, const json& expect);

/// Checks a value of the screen's records, as the `data` variable gives them (Expectations.cpp).
/// @param screen The screen.
/// @param expect `{"data": "notes[0].title", "is": "Plan"}`.
/// @return "" if it holds, else what is wrong.
[[nodiscard]] std::string checkData(Screen& screen, const json& expect);

/// Checks a node expectation: whether it exists, its text, or a property.
/// @param root Where to look: the window's root panel.
/// @param expect {"node": "#id" or { "role", "name"? }, "nth", "exists" | "text" | "property" + "is"}.
/// @return The problem, or an empty string if it holds.
[[nodiscard]] std::string checkNode(Panel& root, const json& expect);

/// Finds the n-th node a target names: "#id" (shown only, or any), or an object of "role" and an optional "name" (shown
/// only: hidden nodes aren't in the accessibility tree).
/// @param root Where to look.
/// @param target "#id" or { "role", "name"? }, as the file was checked.
/// @param nth How many matches to skip.
/// @param shownOnly For "#id": whether hidden nodes are skipped.
/// @return The node, or nullptr.
[[nodiscard]] Panel* findTarget(Panel& root, const json& target, long long nth, bool shownOnly);

/// How a problem names a target.
/// @param target "#id" or { "role", "name"? }.
/// @param nth Its "nth".
/// @return "#title", "#card (nth 2)", "button 'Save'".
[[nodiscard]] std::string targetName(const json& target, long long nth);

} // namespace affresco::automation::detail
