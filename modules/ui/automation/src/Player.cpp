/// @file
/// detail::Player: the steps that act (pointer, keyboard, revisions, actions, resizing, time) and the ones that
/// draw. Expectations of state and nodes are in Expectations.cpp.

#include "Player.hpp"

#include "Headless.hpp" // the render module's ManualClock
#include "Internal.hpp"
#include "Pictures.hpp"
#include "affresco/core/Utf8.hpp"

#include <affresco/Screen.hpp>
#include <affresco/render/Window.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string_view>
#include <utility>

namespace affresco::automation::detail {

namespace {

/// The name a step's kind: the key that says what it does.
/// @param step The step.
/// @return The kind, or "note" for a step that is only a comment.
std::string kindOf(const json& step) {
	// What qualifies a step rather than says what it does
	static constexpr std::array<std::string_view, 15> qualifiers{"nth",     "note",  "to",    "toNth", "dx",
	                                                             "dy",      "moves", "event", "with",  "as",
	                                                             "verdict", "ms",    "rest",  "hold",  "factor"};
	for(const auto& [key, value] : step.items())
		if(std::ranges::find(qualifiers, key) == qualifiers.end()) return key;
	return "note";
}

/// Where a target is looked for: the question the window asks (Window::confirm()), when it is shown and holds a
/// node of that role and name, as a person sees it on top; then Sculpt's bar and handles (Window::sculptLayer()), the
/// same way; else the screen.
/// @param window The window.
/// @param target "#id" or { "role", "name"? }.
/// @return The panel to look in.
Panel& whereToFind(Window& window, const json& target) {
	Panel* asked = window.confirmation();
	if(asked && target.is_object() && findTarget(*asked, target, 0, true)) return *asked;
	Panel* sculpted = window.sculptLayer(); // Sculpt's bar and handles, by their roles
	if(sculpted && target.is_object() && findTarget(*sculpted, target, 0, true)) return *sculpted;
	return window.root();
}

} // namespace

Player::~Player() {
	if(answering_) stage_.window.setFileDialogHandler({});
}

void Player::play() {
	const std::vector<json>& steps = stage_.scenario.steps;
	// An error in a handler stops its action without a word to the person: a scenario fails at the step it came in,
	// unless the step says it raises it ("error")
	const auto errors = std::make_shared<std::vector<std::string>>(); // shared: the screen may outlive the player
	stage_.screen.onError([errors](const std::string& message) { errors->push_back(message); });
	for(std::size_t i = 0; i < steps.size(); ++i) {
		const auto started = std::chrono::steady_clock::now(); // the computer's time, which the scenario's clock isn't
		const auto timed = [&] {
			result_.stepMilliseconds.push_back(
			    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
		};
		try {
			// Time moves only on `wait`: what a handler leaves for the next frame (a focus step, a timer of 0 ms) runs
			// at the next wait, `{"wait": 0}` included. Running a frame after every step instead would change what
			// the rendering check's golden images recorded (the code editor's palette), so it is the maintainer's call
			playStep(steps[i], i + 1);
			const std::string expected = steps[i].value("error", "");
			const auto raised = std::ranges::find_if(
			    *errors, [&expected](const std::string& message) { return message.contains(expected); });
			if(!expected.empty() && raised == errors->end()) {
				const std::string came = errors->empty() ? "no error" : "the error " + errors->front();
				throw StepError(came + ", expected one with \"" + expected + "\"");
			}
			if(!expected.empty()) errors->erase(raised);
			if(!errors->empty()) throw StepError(errors->front());
			timed();
		} catch(const std::exception& error) { // StepError, or what the screen threw (a DocumentError)
			// A command's refusal names the command itself: "'addCard' would ask (...)"
			const std::string kind = kindOf(steps[i]);
			result_.failures.push_back({i + 1, (kind == "command" ? "" : kind + ": ") + error.what()});
			timed();
			return;
		}
		result_.stepsPlayed = i + 1;
	}
}

void Player::playStep(const json& step, std::size_t number) {
	if(playPointer(step) || playTouch(step)) return;
	using Play = void (*)(Player&, const json&, std::size_t);
	// The first of these keys the step has says what it does, in this order
	static constexpr std::array<std::pair<const char*, Play>, 11> plays{{
	    {"type", [](Player& player, const json& at, std::size_t) { player.type(at["type"].get<std::string>()); }},
	    {"key", [](Player& player, const json& at, std::size_t) { player.key(at["key"].get<std::string>()); }},
	    {"revision",
		 [](Player& player, const json& at, std::size_t) {
		     std::string error;
		     if(!player.stage_.screen.applyRevision(at["revision"].dump(), &error))
			     throw StepError("refused: " + error);
	     }},
	    {"propose",
		 [](Player& player, const json& at, std::size_t) {
		     const RevisionResult result = player.stage_.screen.submitRevision(at["propose"].dump());
		     if(result.status == RevisionStatus::Rejected) throw StepError("refused: " + result.error);
	     }},
	    {"action",
		 [](Player& player, const json& at, std::size_t) {
		     player.stage_.screen.runAction(at["action"].get<std::string>(), player.stage_.window.root(),
			                                at.value("event", json::object()).dump());
	     }},
	    {"command", [](Player& player, const json& at, std::size_t index) { player.command(at, index); }},
	    {"resize",
		 [](Player& player, const json& at, std::size_t) {
		     player.stage_.window.setSize(at["resize"][0].get<int>(), at["resize"][1].get<int>());
	     }},
	    {"wait", [](Player& player, const json& at, std::size_t) { player.wait(at["wait"].get<double>()); }},
	    {"choose", [](Player& player, const json& at, std::size_t) { player.choose(at); }},
	    {"capture", [](Player& player, const json& at,
		               std::size_t index) { player.picture(at["capture"].get<std::string>(), true, index); }},
	    {"expect", [](Player& player, const json& at, std::size_t index) { player.expect(at["expect"], index); }},
	}};
	for(const auto& [key, play] : plays) {
		if(step.contains(key)) {
			play(*this, step, number);
			return;
		}
	} // none: a step that is only a "note"
}

void Player::copyFixture(const std::string& from, const std::string& name) {
	const std::filesystem::path folder = std::filesystem::weakly_canonical(stage_.scenario.screen.parent_path());
	const std::filesystem::path source = std::filesystem::weakly_canonical(folder / std::filesystem::path(from));
	const auto [end, rest] = std::ranges::mismatch(folder, source);
	if(end != folder.end() || !std::filesystem::is_regular_file(source))
		throw StepError("choose: '" + from + "' isn't a file inside the scenario's screens folder");
	std::error_code error;
	std::filesystem::copy_file(source, stage_.scratch / name, std::filesystem::copy_options::overwrite_existing, error);
	if(error) throw StepError("choose: '" + from + "' can't be copied: " + error.message());
}

void Player::choose(const json& step) {
	if(step.contains("from")) copyFixture(step["from"].get<std::string>(), step["choose"].get<std::string>());
	const json& file = step["choose"];
	chosen_ = file.is_string() ? (stage_.scratch / file.get<std::string>()).string() : std::string();
	if(answering_) return;
	answering_ = true;
	stage_.window.setFileDialogHandler([this](const FileDialog&) {
		return chosen_.empty() ? std::vector<std::string>() : std::vector<std::string>{chosen_};
	});
}

void Player::holdModifiers(Mods mods, affresco::Action action) {
	static constexpr std::array<std::pair<int, Key>, 4> keys = {
	    {{0x1, Key::LeftShift}, {0x2, Key::LeftControl}, {0x4, Key::LeftAlt}, {0x8, Key::LeftSuper}}};
	Mods held = action == affresco::Action::Press ? Mods{} : mods;
	for(const auto& [bit, key] : keys) {
		if((mods.bits & bit) == 0) continue;
		if(action == affresco::Action::Press) held.bits |= bit;
		else held.bits &= ~bit;
		stage_.window.routeKey({key, 0, action, held});
	}
}

bool Player::playPointer(const json& step) {
	using affresco::Action;
	Window& window = stage_.window;
	const int nth = step.value("nth", 0);
	const Mods mods = step.contains("mods") ? parseModifiers(step["mods"].get<std::string>()).value_or(Mods{}) : Mods{};
	const auto button = [&](const json& target, Action action, MouseButton which = MouseButton::Left) {
		const Vec2 at = pointOf(target, nth);
		window.routeMouseMove(at);
		window.routeMouseButton({which, action, mods, at});
	};
	holdModifiers(mods, Action::Press); // held as a person holds them, over the whole step
	bool played = true;
	if(step.contains("move")) {
		window.routeMouseMove(pointOf(step["move"], nth));
	} else if(step.contains("click")) {
		button(step["click"], Action::Press, MouseButton::Left);
		button(step["click"], Action::Release, MouseButton::Left);
	} else if(step.contains("rightClick")) {
		button(step["rightClick"], Action::Press, MouseButton::Right);
		button(step["rightClick"], Action::Release, MouseButton::Right);
	} else if(step.contains("press")) {
		button(step["press"], Action::Press, MouseButton::Left);
	} else if(step.contains("release")) {
		button(step["release"], Action::Release, MouseButton::Left);
	} else if(step.contains("drag")) {
		drag(step);
	} else if(step.contains("stroke")) {
		stroke(step["stroke"], mods);
	} else if(step.contains("scroll")) {
		const Vec2 at = pointOf(step["scroll"], nth);
		window.routeMouseMove(at);
		window.routeScroll({{step.value("dx", 0.0f), step.value("dy", 0.0f)}, at});
	} else {
		played = false;
	}
	holdModifiers(mods, Action::Release);
	return played;
}

void Player::drag(const json& step) {
	Window& window = stage_.window;
	const int nth = step.value("nth", 0);
	const Vec2 from = pointOf(step["drag"], nth);
	window.routeMouseMove(from);
	const Mods mods = step.contains("mods") ? parseModifiers(step["mods"].get<std::string>()).value_or(Mods{}) : Mods{};
	window.routeMouseButton({MouseButton::Left, affresco::Action::Press, mods, from});
	// The drop target is found once the drag has started: what it moves may change the layout
	const Vec2 to = pointOf(step["to"], step.value("toNth", 0));
	const int moves = step.value("moves", 4);
	// Timed, the pointer has a speed: a part with momentum trails it, and a short hold makes a flick. Untimed, the
	// moves and the release come at one instant, as they always have. Checked when read; bounded again here.
	const bool timed = step.contains("ms");
	const double each = std::clamp(step.value("ms", 0.0), 0.0, detail::maxDragMs) / moves;
	for(int i = 1; i <= moves; ++i) {
		if(timed) wait(each);
		const float along = static_cast<float>(i) / static_cast<float>(moves);
		window.routeMouseMove({from.x + (to.x - from.x) * along, from.y + (to.y - from.y) * along});
	}
	if(const double hold = std::clamp(step.value("hold", 0.0), 0.0, detail::maxDragMs); hold > 0.0) wait(hold);
	window.routeMouseButton({MouseButton::Left, affresco::Action::Release, mods, to});
}

void Player::stroke(const json& points, Mods mods) {
	Window& window = stage_.window;
	const auto pointAt = [&points](std::size_t index) {
		return Vec2{points[index][0].get<float>(), points[index][1].get<float>()};
	};
	const Vec2 from = pointAt(0);
	window.routeMouseMove(from);
	window.routeMouseButton({MouseButton::Left, affresco::Action::Press, mods, from});
	for(std::size_t index = 1; index < points.size(); ++index) window.routeMouseMove(pointAt(index));
	window.routeMouseButton({MouseButton::Left, affresco::Action::Release, mods, pointAt(points.size() - 1)});
}

void Player::type(const std::string& text) {
	for(const char32_t codepoint : affresco::detail::fromUtf8(text)) stage_.window.routeChar({codepoint});
}

void Player::key(const std::string& name) {
	const std::optional<KeyPress> press = parseKey(name); // checked when the file was read
	if(!press) throw StepError("unknown key '" + name + "'");
	stage_.window.routeKey({press->key, 0, affresco::Action::Press, press->mods});
	stage_.window.routeKey({press->key, 0, affresco::Action::Release, press->mods});
}

void Player::wait(double milliseconds) {
	// Each timer runs at its own time, as it would in real time: a repeating timer runs once per period, and an
	// animation draws each of its frames. Times are rounded up to the microsecond, so a timer's due time is never
	// missed by a rounding error.
	double remaining = milliseconds;
	for(std::size_t runs = 0;; ++runs) {
		if(runs > maxTimerRunsPerWait) throw StepError("timers keep coming due: they never let the time move on");
		const std::optional<double> next = stage_.window.secondsToNextTimer();
		const double step = next ? std::min(std::ceil(*next * 1e6) / 1e3, remaining) : remaining;
		stage_.clock.advance(step);
		remaining -= step;
		stage_.window.render(); // runs the due timers and deferred tasks; draws on a window that can
		if(remaining <= 0.0) return;
	}
}

void Player::picture(const std::string& name, bool capture, std::size_t number) {
	if(!stage_.options.pictures) throw StepError("pictures aren't available here: this run has no OpenGL");
	stage_.screen.waitForImages(); // image files decode on a worker thread: every one belongs in the picture
	Picture taken = takePicture({stage_.window, stage_.scenario.scale, stage_.scratch, stage_.scenario.morph},
	                            stage_.scenario.name + "-" + name, capture ? PictureKind::Capture : PictureKind::Expect,
	                            stage_.options);
	if(!taken.problem.empty()) result_.failures.push_back({number, "image " + taken.name + ": " + taken.problem});
	result_.pictures.push_back(std::move(taken));
}

void Player::expect(const json& expect, std::size_t number) {
	if(expect.contains("image")) return picture(expect["image"].get<std::string>(), false, number);

	// What the last event changed is shown once its deferred tasks have run, and positions once laid out
	stage_.window.runDeferredTasks();
	static_cast<void>(stage_.window.panelAt({}));
	const std::string problem = expect.contains("state") ? checkState(stage_.screen, expect)
	                            : expect.contains("data")
	                                ? checkData(stage_.screen, expect)
	                                : checkNode(whereToFind(stage_.window, expect["node"]), expect);
	if(!problem.empty()) result_.failures.push_back({number, problem});
}

Vec2 Player::pointOf(const json& target, int nth) {
	if(target.is_array()) return {target[0].get<float>(), target[1].get<float>()};

	static_cast<void>(stage_.window.panelAt({})); // lays out, so the bounds are current
	const Panel* panel = findTarget(whereToFind(stage_.window, target), target, nth, true);
	if(!panel)
		throw StepError("no shown node " + (target.is_string() ? "'" + target.get<std::string>() + "'" +
		                                                             (nth ? " (nth " + std::to_string(nth) + ")" : "")
		                                                       : targetName(target, nth)));
	const Rect& bounds = panel->bounds(); // its centre, through its transforms
	return panel->worldTransform().apply({(bounds.left + bounds.right) / 2.0f, (bounds.top + bounds.bottom) / 2.0f});
}

} // namespace affresco::automation::detail
