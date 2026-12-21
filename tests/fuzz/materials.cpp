/// @file
/// Fuzzes materials, light and weight: a script of material values and sections, looks set on parts, light, weights and
/// pointer streams with waits over a small screen with glass nested, transformed and inside cached, translucent and
/// snapshot subtrees, and cards that have a weight. The script runs on a headless window and, when the input asks for
/// pixels and a display is there, on a hidden window that draws. It must never crash; every part's material and weight,
/// and the window's light, stay within their ranges; a frame blurs behind at most eight glass parts; settled, a frame
/// drawn from the damage alone is the frame drawn afresh, pixel for pixel; and once every carry and spring has
/// settled, the window has no timer left and draws nothing more. Every update gives what a full pass gives
/// (AFFRESCOUI_VERIFY_UPDATES=1).
///
/// The input is a JSON object: "steps", a list of at most 64 steps; optionally "screen", a screen document in place of
/// the built-in one (its window is made 320 by 200); and "pixels", true to run the drawing window too. A number in a
/// step may also be "nan", "inf" or "-inf". A step is an object with one of these keys:
/// - "revision": a revision;
/// - "material": [id, value], a revision setting that part's "material" key;
/// - "materials": an object, a revision setting the "materials" section; [name, value] sets one entry;
/// - "token": [name, value], a revision setting one of the document's tokens (as "kit.lightAngle");
/// - "look": [id, kind, blur, saturation, refraction, rim, grain, elevation, [r, g, b, a]], set on the part directly;
/// - "weight": [id, mass, bounce, friction], set on the part directly; "weight": [id] takes it away;
/// - "light": [angle, height, warmth], set on the window;
/// - "press", "move", "release": [x, y], the pointer; "scroll": [x, y, dx, dy], the wheel;
/// - "drag": {"from": [x, y], "to": [x, y], "ms": 0 to 600, "hold": 0 to 600}, a press, moves over "ms", a still hold
///   and a release, the clock advancing with them;
/// - "carry": [id, x, y], "carryTo": [x, y], "drop": [x, y] or "cancel": the window's carry, driven directly;
/// - "wait": milliseconds, 0 to 300: the clocks advance and the windows draw a frame per 16 ms.
/// The bounds are checked after every step and the pixels every fourth step once settled; at the end the pointer is let
/// go, the carry dropped, the morph released, and everything run out.

#include "Fuzz.hpp"

#include "Headless.hpp"

#include <affresco/affresco.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/// Silences the log and turns verify mode on before the first input.
/// @return 0.
extern "C" int LLVMFuzzerInitialize(int* /*argc*/, char*** /*argv*/) {
	affresco::fuzz::silenceLog();
	::setenv("AFFRESCOUI_VERIFY_UPDATES", "1", 1); // every screen made checks its updates
	return 0;
}

namespace {

using affresco::json;

constexpr int windowWidth = 320;  ///< Every window's width: small, so the pixels are quick to compare.
constexpr int windowHeight = 200; ///< Every window's height.
constexpr double frameMs = 16.0;  ///< A frame, in milliseconds.
/// The longest everything may take to settle once let go: a spring's 2 s, a morph's, and room.
constexpr int settleFrames = static_cast<int>(4000.0 / frameMs);

/// The screen scripts run on when they bring none: three cards that have a weight in a column that scrolls, a glass
/// menu over them with glass inside it, a turned glass part, and glass inside a cached, a translucent and a snapshot
/// subtree. Its materials are set on the parts once loaded (builtInLooks()), and also written in the document, which
/// is tried first, for when the format reads them.
constexpr const char* builtInScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"window": { "width": 320, "height": 200 },
	"state": { "rows": [ "a", "b", "c", "d", "e", "f" ], "shown": true },
	"actions": {
		"add": [ { "push": "state.rows", "value": "{{event.v}}" } ],
		"drop": [ { "remove": "state.rows", "at": 0 } ],
		"toggle": [ { "set": "state.shown", "to": "{{!state.shown}}" } ]
	},
	"root": { "id": "root", "color": "#f1f5f9", "children": [
		{ "type": "column", "id": "board", "x": 8, "y": 8, "width": 140, "height": 184, "gap": 6, "scroll": "vertical",
		  "color": "#e2e8f0", "children": [
			{ "id": "card1", "height": 40, "color": "#6366f1", "radius": 6 },
			{ "id": "card2", "height": 40, "color": "#22c55e", "radius": 6 },
			{ "id": "card3", "height": 40, "color": "#f97316", "radius": 6 },
			{ "type": "label", "repeat": { "for": "row", "in": "state.rows" }, "text": "{{row}}" }
		] },
		{ "id": "menu", "x": 100, "y": 20, "width": 120, "height": 100, "radius": 10, "visible": "{{state.shown}}",
		  "children": [
			{ "type": "label", "text": "Menu" },
			{ "id": "inner", "x": 10, "y": 40, "width": 80, "height": 40, "radius": 6 }
		] },
		{ "id": "tilted", "x": 230, "y": 20, "width": 70, "height": 50, "rotate": 8, "scale": 1.2 },
		{ "id": "cached", "x": 160, "y": 130, "width": 60, "height": 60, "cache": true, "color": "#0ea5e9",
		  "children": [ { "id": "cachedGlass", "x": 10, "y": 10, "width": 40, "height": 40 } ] },
		{ "id": "faded", "x": 230, "y": 90, "width": 70, "height": 50, "opacity": 0.6, "color": "#a855f7",
		  "children": [ { "id": "fadedGlass", "x": 10, "y": 10, "width": 50, "height": 30 } ] },
		{ "id": "thumbSource", "width": 60, "height": 40, "snapshot": "thumb", "color": "#eab308",
		  "children": [ { "id": "snapGlass", "x": 5, "y": 5, "width": 50, "height": 30 } ] },
		{ "type": "image", "source": "thumb", "x": 230, "y": 150, "width": 60, "height": 40 }
	] }
})json";

/// Where the built-in screen's materials go, and which parts have a weight.
struct Placement {
	const char* id = "";   ///< The part.
	const char* name = ""; ///< The kit's material it uses ("" for none).
	bool weighed = false;  ///< Whether it has a weight.
};

/// The built-in screen's placements.
constexpr std::array<Placement, 9U> placements{{
    {"card1", "paper", true},
    {"card2", "card", true},
    {"card3", "metal", true},
    {"menu", "glass", false},
    {"inner", "frost", false},
    {"tilted", "glass", false},
    {"cachedGlass", "glass", false},
    {"fadedGlass", "glass", false},
    {"snapGlass", "glass", false},
}};

/// The look a kit material's name stands for, for when the document's materials are set on parts directly.
/// @param name The kit's name.
/// @return The look.
affresco::MaterialLook kitLook(const std::string& name) {
	using affresco::MaterialKind;
	if(name == "glass") return {.kind = MaterialKind::Glass, .blur = 16.0f, .rim = 0.5f};
	if(name == "frost") return {.kind = MaterialKind::Glass, .blur = 32.0f, .saturation = 1.4f};
	if(name == "paper") return {.kind = MaterialKind::Paper, .grain = 0.1f, .elevation = 2.0f};
	if(name == "card") return {.kind = MaterialKind::Paper, .elevation = 8.0f};
	if(name == "metal") return {.kind = MaterialKind::Metal, .rim = 0.8f, .grain = 0.2f};
	return {.kind = MaterialKind::Matte};
}

/// The built-in screen with its materials and weights written in: a "material" key on each part placed, and a
/// "weight" ("mass" in its material's entry) through a "materials" section of its own.
/// @return The document.
std::string builtInWithMaterials() {
	json document = json::parse(builtInScreen);
	document["materials"] = {{"heavy", {{"base", "card"}, {"mass", 2.0}, {"bounce", 0.3}}}};
	const auto place = [](auto& self, json& node, const Placement& placement) -> void {
		if(node.contains("id") && node["id"] == placement.id) {
			node["material"] = placement.weighed ? json("heavy") : json(placement.name);
			return;
		}
		if(node.contains("children"))
			for(json& child : node["children"]) self(self, child, placement);
	};
	for(const Placement& placement : placements) place(place, document["root"], placement);
	return document.dump();
}

/// A number from a step: a JSON number, or "nan", "inf" or "-inf"; out of a float's range gives an infinity.
/// @param value The value.
/// @param fallback What anything else gives.
/// @return The number.
float number(const json& value, float fallback) {
	if(value.is_number()) {
		const double wide = value.get<double>();
		if(!std::isfinite(wide) || std::abs(wide) <= std::numeric_limits<float>::max()) return static_cast<float>(wide);
		return wide > 0.0 ? std::numeric_limits<float>::infinity() : -std::numeric_limits<float>::infinity();
	}
	if(value == "nan") return std::numeric_limits<float>::quiet_NaN();
	if(value == "inf") return std::numeric_limits<float>::infinity();
	if(value == "-inf") return -std::numeric_limits<float>::infinity();
	return fallback;
}

/// A time from a step, cut to 0 to a limit; NaN gives 0.
/// @param value The value.
/// @param limit The longest.
/// @return Milliseconds.
double milliseconds(const json& value, double limit) {
	const double ms = number(value, 0.0f);
	return ms > 0.0 ? std::min(ms, limit) : 0.0;
}

/// The number at one place of a step's list.
/// @param list The list.
/// @param index The place.
/// @param fallback What a missing or other value gives.
/// @return The number.
float at(const json& list, std::size_t index, float fallback = 0.0f) {
	return list.is_array() && index < list.size() ? number(list[index], fallback) : fallback;
}

/// A point from [x, y].
/// @param list The list.
/// @param first Where x is.
/// @return The point.
affresco::Vec2 point(const json& list, std::size_t first = 0) { return {at(list, first), at(list, first + 1u)}; }

/// A screen built on one window: the headless one, or the hidden one that draws.
struct Side {
	affresco::detail::ManualClock* clock = nullptr; ///< Its time.
	affresco::Window* window = nullptr;             ///< Its window.
	std::optional<affresco::Screen> screen{};       ///< The screen, once loaded.
	affresco::Connection listening{};               ///< Its errors, watched for a failed update check.
	bool pressed = false;                           ///< Whether the pointer's button is down.
	affresco::Vec2 lastPointer{};                   ///< Where the pointer last was.

	/// Loads and builds a screen, Morph on.
	/// @param document The screen document.
	/// @return false if the document is refused.
	bool load(const std::string& document) {
		try {
			screen.emplace(affresco::Screen::fromString(document));
			listening = screen->onError([](const std::string& message) {
				if(message.starts_with("update check: "))
					affresco::fuzz::broken("a partial update gives what a full one gives");
			});
			window->morph().setEnabled(true); // springs run through Morph
			screen->build(*window);
			window->render();
		} catch(const affresco::DocumentError&) {
			screen.reset();
			return false; // refused, with a message that names the place
		}
		return true;
	}

	/// A part by its id.
	/// @param id The id, a string or anything else.
	/// @return The part, or nullptr.
	[[nodiscard]] affresco::Panel* part(const json& id) const {
		return id.is_string() ? window->root().findById(id.get<std::string>()) : nullptr;
	}
};

/// The clock of drawing()'s application.
/// @return It.
affresco::detail::ManualClock& drawingClock() {
	static affresco::detail::ManualClock clock;
	return clock;
}

/// The hidden windows' application, made once: none where there is no display.
/// @return It, or nullptr.
affresco::Application* drawing() {
	static affresco::Application* const app = [] -> affresco::Application* {
		try { // never destroyed: libFuzzer may exit from anywhere, and the display goes with the process
			const affresco::ApplicationOptions options{.clock = &drawingClock(), .hiddenWindows = true};
			return std::make_unique<affresco::Application>(options).release();
		} catch(const std::exception&) {
			return nullptr; // no display: the drawing checks are skipped
		}
	}();
	return app;
}

/// Checks what any frame must keep: every part's material and weight within their ranges, the light within its,
/// and at most eight glass parts blurred.
/// @param side The window.
void checkBounds(const Side& side) {
	const auto walk = [](auto& self, const affresco::Panel& panel) -> void {
		if(const affresco::MaterialLook* look = panel.material();
		   look != nullptr && (look->kind == affresco::MaterialKind::None || *look != look->clamped()))
			affresco::fuzz::broken("a part's material is within its ranges, and None is no material");
		if(const affresco::Weight* weight = panel.weight(); weight != nullptr && *weight != weight->clamped())
			affresco::fuzz::broken("a part's weight is within its ranges");
		for(const auto& child : panel.children()) self(self, *child);
	};
	walk(walk, side.window->root());
	const affresco::Light light = side.window->light();
	if(!(light == light.clamped())) affresco::fuzz::broken("the window's light is within its ranges");
	const affresco::FrameStatistics& frame = side.window->frameStatistics();
	if(frame.backdropPasses > affresco::materialLimits::maxBlurredGlassPerFrame)
		affresco::fuzz::broken("a frame blurs behind at most eight glass parts");
	if(frame.backdropPasses > 0u && frame.backdropPixels == 0u) affresco::fuzz::broken("a backdrop pass copies pixels");
}

/// Draws a frame on one side, then checks its bounds.
/// @param side The window.
void draw(const Side& side) {
	side.window->render();
	checkBounds(side);
}

/// The script's windows.
struct Run {
	affresco::detail::ManualClock clock{}; ///< The headless window's time.
	std::unique_ptr<affresco::Window> headless =
	    affresco::detail::createHeadlessWindow(windowWidth, windowHeight, clock); ///< The window that doesn't draw.
	std::deque<Side> sides{}; ///< The headless side first; a deque, so a side never moves.

	Run() = default;
	Run(const Run&) = delete;
	Run& operator=(const Run&) = delete;
	Run(Run&&) = delete;
	Run& operator=(Run&&) = delete;

	/// Lets the screens go before the drawing window.
	~Run() {
		for(Side& side : sides) side.screen.reset();
		if(sides.size() > 1u) drawing()->destroyWindow(*sides.back().window);
	}
};

/// Advances every clock and draws every window, a frame per 16 ms.
/// @param run The windows.
/// @param ms How long, at least 0.
void wait(const Run& run, double ms) {
	do {
		const double step = std::min(ms, frameMs);
		for(const Side& side : run.sides) {
			side.clock->advance(step);
			draw(side);
		}
		ms -= step;
	} while(ms > 0.0);
}

/// Applies a revision to every screen; a refusal is the document's answer.
/// @param run The windows.
/// @param revision The revision.
void revise(Run& run, const json& revision) {
	const std::string text = revision.dump();
	for(Side& side : run.sides) {
		if(!side.screen) continue;
		try {
			side.screen->applyRevision(text);
		} catch(const affresco::DocumentError&) { // NOLINT(bugprone-empty-catch): refused, naming the place
		}
		draw(side);
	}
}

/// The revision a step stands for: a revision itself, a part's "material", the "materials" section or a token.
/// @param step The step.
/// @return The revision, or null if the step is none of these.
json revisionOf(const json& step) {
	const auto set = [](const std::string& path, const json& value) {
		return json{{"author", "user"}, {"set", {{path, value}}}};
	};
	const auto pair = [&step](const char* key) {
		return step.contains(key) && step[key].is_array() && step[key].size() == 2u && step[key][0].is_string();
	};
	const auto object = [&step](const char* key) { return step.contains(key) && step[key].is_object(); };
	if(object("revision")) return step["revision"];
	if(pair("material")) return set("#" + step["material"][0].get<std::string>() + "/material", step["material"][1]);
	if(object("materials")) return set("/materials", step["materials"]);
	if(pair("materials")) return set("/materials/" + step["materials"][0].get<std::string>(), step["materials"][1]);
	if(pair("token")) return set("/tokens/" + step["token"][0].get<std::string>(), step["token"][1]);
	return nullptr;
}

/// The look a "look" step sets: [id, kind, blur, saturation, refraction, rim, grain, elevation, [r, g, b, a]]; any
/// kind, even past the last, and any number, even NaN.
/// @param list The step's value.
/// @return The look, not yet clamped.
affresco::MaterialLook lookOf(const json& list) {
	const affresco::MaterialLook defaults{};
	affresco::MaterialLook look;
	const float kind = at(list, 1u);
	look.kind = static_cast<affresco::MaterialKind>( // any byte: a kind past Matte must give no material
	    std::isfinite(kind) && kind >= 0.0f ? static_cast<std::uint8_t>(std::fmod(kind, 256.0f)) : 0U);
	look.blur = at(list, 2u, defaults.blur);
	look.saturation = at(list, 3u, defaults.saturation);
	look.refraction = at(list, 4u, defaults.refraction);
	look.rim = at(list, 5u, defaults.rim);
	look.grain = at(list, 6u, defaults.grain);
	look.elevation = at(list, 7u, defaults.elevation);
	if(list.size() > 8u && list[8].is_array()) {
		const json& tint = list[8];
		look.tint = {at(tint, 0u, 1.0f), at(tint, 1u, 1.0f), at(tint, 2u, 1.0f), at(tint, 3u, 0.7f)};
	}
	return look;
}

/// Sets what a step sets on a part or the window directly: a look, a weight or the light.
/// @param side The window.
/// @param step The step.
/// @return Whether the step was one of these.
bool setDirectly(const Side& side, const json& step) {
	if(step.contains("light") && step["light"].is_array()) {
		const json& light = step["light"];
		side.window->setLight(
		    {.angle = at(light, 0u, 315.0f), .height = at(light, 1u, 55.0f), .warmth = at(light, 2u)});
		return true;
	}
	const char* key = step.contains("look") ? "look" : step.contains("weight") ? "weight" : nullptr;
	if(key == nullptr || !step[key].is_array() || step[key].empty()) return false;
	const json& list = step[key];
	affresco::Panel* part = side.part(list[0]);
	if(part == nullptr) return true;
	if(std::string_view(key) == "look") part->setMaterial(lookOf(list)); // it must clamp; NaN and all
	else if(list.size() == 1u) part->setWeight(std::nullopt);
	else part->setWeight(affresco::Weight{at(list, 1u, 1.0f), at(list, 2u, 0.15f), at(list, 3u, 0.5f)});
	return true;
}

/// Gives the pointer's press, move, release or scroll to one window.
/// @param side The window.
/// @param step The step.
/// @return Whether the step was one of these.
bool routePointer(Side& side, const json& step) {
	using affresco::Action;
	if(step.contains("move")) {
		side.lastPointer = point(step["move"]);
		side.window->routeMouseMove(side.lastPointer);
	} else if(step.contains("press") || step.contains("release")) {
		const bool press = step.contains("press");
		side.lastPointer = point(step[press ? "press" : "release"]);
		side.window->routeMouseButton(
		    {affresco::MouseButton::Left, press ? Action::Press : Action::Release, {}, side.lastPointer});
		side.pressed = press;
	} else if(step.contains("scroll")) {
		side.window->routeScroll({point(step["scroll"], 2u), point(step["scroll"])});
	} else {
		return false;
	}
	return true;
}

/// Checks where a carry landed: at a finite point.
/// @param landing What its release gave.
void checkLanding(const std::optional<affresco::CarryLanding>& landing) {
	if(landing && !(std::isfinite(landing->point.x) && std::isfinite(landing->point.y)))
		affresco::fuzz::broken("a carry lands at a finite point");
}

/// Drives the window's carry directly: a start on a part, a move, a drop or a cancel.
/// @param side The window.
/// @param step The step.
/// @return Whether the step was one of these.
bool driveCarry(const Side& side, const json& step) {
	affresco::Carry& carry = side.window->carry();
	if(step.contains("carry") && step["carry"].is_array() && !step["carry"].empty()) {
		if(affresco::Panel* part = side.part(step["carry"][0])) carry.start(*part, point(step["carry"], 1u));
	} else if(step.contains("carryTo")) {
		carry.move(point(step["carryTo"]));
	} else if(step.contains("drop")) {
		checkLanding(carry.release(point(step["drop"])));
	} else if(step.contains("cancel")) {
		carry.cancel();
	} else {
		return false;
	}
	if(carry.carrying() && carry.part() == nullptr) affresco::fuzz::broken("a carry carries a part");
	return true;
}

/// Runs a "drag": a press, a move per 8 ms over "ms", a still hold for "hold" ms, and a release, on every window.
/// @param run The windows.
/// @param value The step's value.
void runDrag(Run& run, const json& value) {
	if(!value.is_object()) return;
	const affresco::Vec2 from = point(value.value("from", json())), to = point(value.value("to", json()));
	const double ms = milliseconds(value.value("ms", json()), 600.0);
	const double hold = milliseconds(value.value("hold", json()), 600.0);
	for(Side& side : run.sides) routePointer(side, {{"press", {from.x, from.y}}});
	const int moves = std::max(1, static_cast<int>(ms / 8.0));
	for(int move = 1; move <= moves; ++move) {
		const float share = static_cast<float>(move) / static_cast<float>(moves);
		const affresco::Vec2 here{from.x + (to.x - from.x) * share, from.y + (to.y - from.y) * share};
		for(Side& side : run.sides) {
			side.clock->advance(ms / moves);
			routePointer(side, {{"move", {here.x, here.y}}});
			if(move % 2 == 0) draw(side); // a frame per 16 ms, as a display gives
		}
	}
	wait(run, hold);
	for(Side& side : run.sides) routePointer(side, {{"release", {to.x, to.y}}});
}

/// Runs one step of the script on every window, then checks the bounds.
/// @param run The windows.
/// @param step The step.
void runStep(Run& run, const json& step) {
	if(!step.is_object()) return;
	if(step.contains("wait")) return wait(run, milliseconds(step["wait"], 300.0));
	if(step.contains("drag")) return runDrag(run, step["drag"]);
	if(const json revision = revisionOf(step); !revision.is_null()) return revise(run, revision);
	for(Side& side : run.sides) {
		if(!setDirectly(side, step) && !routePointer(side, step) && !driveCarry(side, step)) return;
		draw(side);
	}
}

/// Whether a window has nothing left to run: no morph or spring, no carry, and no timer.
/// @param side The window.
/// @return true when settled.
bool settled(const Side& side) {
	return !side.window->morph().running() && !side.window->carry().carrying() &&
	       !side.window->secondsToNextTimer().has_value();
}

/// Compares, on the drawing window once settled, a frame drawn from the damage alone with one drawn afresh.
/// @param run The windows.
void comparePixels(Run& run) {
	if(run.sides.size() < 2u || !settled(run.sides.back())) return;
	affresco::Window& window = *run.sides.back().window;
	const std::vector<std::uint8_t> region = affresco::detail::drawOffscreen(window, 1.0f);
	if(region != affresco::detail::drawFromScratch(window, 1.0f, true))
		affresco::fuzz::broken("settled, a frame drawn from the damage is the frame drawn afresh");
	checkBounds(run.sides.back());
}

/// Whether a window still has something running: a morph or spring, a carry, or, where the screen sets no timer of
/// its own, a timer.
/// @param side The window.
/// @param builtIn Whether the screen is the built-in one.
/// @return true while it runs.
bool running(const Side& side, bool builtIn) {
	return side.window->morph().running() || side.window->carry().carrying() ||
	       (builtIn && side.window->secondsToNextTimer().has_value());
}

/// Lets everything go and runs it out: the pointer released, the carry dropped, the morph released, the frame a drop
/// asks for drawn; then checks that every window settles within the limit and, on the built-in screen (which sets no
/// timer of its own), keeps no timer and draws no frame more.
/// @param run The windows.
/// @param builtIn Whether the screen is the built-in one.
void runOut(Run& run, bool builtIn) {
	for(Side& side : run.sides) {
		if(side.pressed) routePointer(side, {{"release", {side.lastPointer.x, side.lastPointer.y}}});
		if(side.window->carry().carrying()) (void)side.window->carry().release(side.lastPointer);
		side.window->morph().release();
	}
	wait(run, 0.0); // the frame a drop asks for: its morph is planned at that layout, and runs from there
	const auto anyRunning = [&run, builtIn] {
		return std::ranges::any_of(run.sides, [builtIn](const Side& side) { return running(side, builtIn); });
	};
	for(int frame = 0; frame < settleFrames && anyRunning(); ++frame) wait(run, frameMs);
	if(anyRunning()) affresco::fuzz::broken("every carry and spring settles once let go, and leaves no timer");
	comparePixels(run);
	if(!builtIn) return;
	wait(run, 0.0);
	const std::uint64_t frames = run.sides.front().window->frameStatistics().frames;
	wait(run, 200.0);
	if(run.sides.front().window->frameStatistics().frames != frames)
		affresco::fuzz::broken("settled, a window draws nothing more");
}

/// Sets the built-in screen's materials and weights on its parts directly, for a format that doesn't read them.
/// @param side The window.
void builtInLooks(const Side& side) {
	for(const Placement& placement : placements) {
		affresco::Panel* part = side.window->root().findById(placement.id);
		if(part == nullptr) continue;
		part->setMaterial(kitLook(placement.name));
		if(placement.weighed) part->setWeight(affresco::Weight{.mass = 2.0f, .bounce = 0.3f});
	}
	side.window->render();
}

/// Loads the screen on one window: the input's, or the built-in one, its materials in the document if the format reads
/// them, else set on the parts.
/// @param side The window.
/// @param document The input's document, or "" for the built-in one.
/// @return false if the document is refused.
bool loadSide(Side& side, const std::string& document) {
	if(!document.empty()) return side.load(document);
	static const bool documentHasMaterials = [] { // the format reads materials once g11c is in: tried once
		const affresco::detail::ManualClock clock;
		const std::unique_ptr<affresco::Window> window = affresco::detail::createHeadlessWindow(64, 64, clock);
		try {
			affresco::Screen::fromString(builtInWithMaterials()).build(*window);
			return true;
		} catch(const affresco::DocumentError&) {
			return false;
		}
	}();
	if(documentHasMaterials) return side.load(builtInWithMaterials());
	if(!side.load(builtInScreen)) affresco::fuzz::broken("the built-in screen loads");
	builtInLooks(side);
	return true;
}

/// Opens the input's windows: the headless one, and the drawing one if asked and there is a display.
/// @param run The windows.
/// @param document The input's document, or "" for the built-in one.
/// @param pixels Whether to open the drawing window.
/// @return false if the document is refused.
bool open(Run& run, const std::string& document, bool pixels) {
	Side& headless = run.sides.emplace_back();
	headless.clock = &run.clock;
	headless.window = run.headless.get();
	if(!loadSide(headless, document)) return false;
	affresco::Application* app = pixels ? drawing() : nullptr;
	if(app == nullptr) return true;
	Side& drawn = run.sides.emplace_back();
	drawn.clock = &drawingClock();
	drawn.window = &app->createWindow("materials", windowWidth, windowHeight);
	return loadSide(drawn, document);
}

} // namespace

/// libFuzzer's entry point: runs the input's script on a headless window, and on a drawing one if asked, checking the
/// bounds after each step, the pixels every fourth, and that everything settles to an idle window at the end.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	json input = affresco::fuzz::untrusted(affresco::fuzz::text(data, size));
	if(!input.is_object()) return 0;
	const json steps = input.value("steps", json::array());
	if(!steps.is_array()) return 0;
	std::string document;
	if(input.contains("screen") && input["screen"].is_object()) {
		input["screen"]["window"] = {{"width", windowWidth}, {"height", windowHeight}};
		document = input["screen"].dump();
	}
	Run run;
	if(!open(run, document, input.contains("pixels") && input["pixels"] == true)) return 0;
	std::size_t ran = 0;
	for(const json& step : steps) {
		if(++ran > 64u) break;
		runStep(run, step);
		if(ran % 4u == 0u) comparePixels(run);
	}
	runOut(run, document.empty());
	return 0;
}
