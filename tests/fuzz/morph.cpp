/// @file
/// Fuzzes Morph: a script of changes, time steps, captures mid-morph and scrubbing over a small screen (two columns of
/// keyed and unkeyed rows, a component and a label), run on two headless windows, Morph on and Morph off, on clocks
/// kept together. It must never crash; every morph settles within a bounded time once nothing holds it; once settled,
/// the two windows' panels are the same (Morph is a picture only); its statistics never decrease; and every update
/// gives what a full pass gives (AFFRESCOUI_VERIFY_UPDATES=1).
///
/// The input is a JSON object: "steps", a list of at most 64 steps, and optionally "screen", a screen document in place
/// of the built-in one. A step is an object with one of these keys:
/// - "revision": a revision, applied to both screens;
/// - "action": an action's name, run on both with "event" (an object) as its event;
/// - "morph": [id, policy], a revision setting a part's "morph" key ("root" for the root);
/// - "wait": milliseconds, 0 to 300: both clocks advance and both windows draw a frame per 16 ms;
/// - "capture": a cause (0 to 4), taken mid-morph on the window with Morph on, before a frame;
/// - "hold", "progress" (0 to 1), "release": scrubbing the morph on the window with Morph on.
/// Statistics are read after every step; at the end, the morph is released and run out, and the panels compared.

#include "Fuzz.hpp"

#include "Headless.hpp"
#include "MorphTwins.hpp" // tests/unit

#include <affresco/affresco.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>

/// Silences the log and turns verify mode on before the first input.
/// @return 0.
extern "C" int LLVMFuzzerInitialize(int* /*argc*/, char*** /*argv*/) {
	affresco::fuzz::silenceLog();
	::setenv("AFFRESCOUI_VERIFY_UPDATES", "1", 1); // every screen made checks its updates
	return 0;
}

namespace {

/// The screen scripts run on when they bring none: two columns of rows from the state, keyed and not, a component
/// used for each card, and a label.
constexpr const char* builtInScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"window": { "width": 480, "height": 320 },
	"state": {
		"title": "Board",
		"accent": "#6366f1",
		"left": [ { "id": 1, "title": "One" }, { "id": 2, "title": "Two" }, { "id": 3, "title": "Three" } ],
		"right": [ "a", "b" ]
	},
	"components": {
		"card": {
			"params": { "title": "", "color": "#ffffff" },
			"node": { "type": "row", "height": 24, "color": "{{color}}", "radius": 4,
			          "children": [ { "type": "label", "text": "{{title}}" } ] }
		}
	},
	"actions": {
		"move": [ { "push": "state.right", "value": "{{state.left[0].title}}" },
		          { "remove": "state.left", "at": 0 } ],
		"add": [ { "push": "state.left", "value": { "id": "{{length(state.left) + 10}}", "title": "{{event.v}}" } } ],
		"drop": [ { "remove": "state.right", "at": 0 } ],
		"rename": [ { "set": "state.title", "to": "{{event.v}}" } ],
		"tint": [ { "set": "state.accent", "to": "{{event.v}}" } ]
	},
	"root": { "id": "root", "type": "column", "padding": 8, "gap": 8, "children": [
		{ "type": "label", "id": "title", "text": "{{state.title}}", "textColor": "{{state.accent}}" },
		{ "type": "row", "id": "columns", "gap": 8, "children": [
			{ "type": "column", "id": "left", "width": 200, "gap": 4, "children": [
				{ "use": "card", "repeat": { "for": "card", "in": "state.left", "key": "{{card.id}}" },
				  "with": { "title": "{{card.title}}", "color": "{{state.accent}}" } }
			] },
			{ "type": "column", "id": "right", "width": 200, "gap": 4, "children": [
				{ "type": "label", "repeat": { "for": "name", "in": "state.right" }, "text": "{{name}}" }
			] }
		] }
	] }
})json";

/// A screen built on a headless window.
struct Side {
	affresco::detail::ManualClock clock{};                                                              ///< Its time.
	std::unique_ptr<affresco::Window> window = affresco::detail::createHeadlessWindow(480, 320, clock); ///< Its window.
	std::optional<affresco::Screen> screen{}; ///< The screen, once loaded.
	affresco::Connection listening{};         ///< Its errors, watched for a failed update check.

	/// Loads and builds a screen.
	/// @param document The screen document.
	/// @param morph Whether Morph is on.
	/// @return false if the document is refused.
	bool load(const std::string& document, bool morph) {
		try {
			screen.emplace(affresco::Screen::fromString(document));
			listening = screen->onError([](const std::string& message) {
				if(message.starts_with("update check: "))
					affresco::fuzz::broken("a partial update gives what a full one gives");
			});
			window->morph().setEnabled(morph);
			screen->build(*window);
			window->render();
		} catch(const affresco::DocumentError&) {
			return false; // refused, with a message that names the place
		}
		return true;
	}
};

/// The two windows and the statistics last read.
struct Twins {
	Side on;                          ///< Morph on.
	Side off;                         ///< Morph off.
	affresco::MorphStatistics last{}; ///< What on's statistics were after the last step.
};

/// Applies a revision to one screen; a refusal is the document's answer.
/// @param side The screen.
/// @param revision The revision.
void revise(Side& side, const std::string& revision) {
	if(!side.screen) return;
	try {
		side.screen->applyRevision(revision);
	} catch(const affresco::DocumentError&) { // NOLINT(bugprone-empty-catch): refused, with a message naming the place
	}
}

/// Runs an action on one screen; a refusal is the document's answer.
/// @param side The screen.
/// @param name The action.
/// @param event Its event.
void act(Side& side, const std::string& name, const std::string& event) {
	if(!side.screen) return;
	try {
		side.screen->runAction(name, side.window->root(), event);
	} catch(const affresco::DocumentError&) { // NOLINT(bugprone-empty-catch): refused, with a message naming the place
	}
}

/// Advances both clocks and draws both windows, a frame per 16 ms.
/// @param twins The windows.
/// @param ms How long, cut to 0 to 300.
void wait(Twins& twins, double ms) {
	ms = ms > 0.0 ? std::min(ms, 300.0) : 0.0; // NaN too: no time
	do {
		const double step = ms < affresco::test::frameMs ? ms : affresco::test::frameMs;
		twins.on.clock.advance(step);
		twins.off.clock.advance(step);
		twins.on.window->render();
		twins.off.window->render();
		ms -= step;
	} while(ms > 0.0);
}

/// The revision a "morph" step stands for: [id, policy] sets that part's "morph" key.
/// @param step The step's value.
/// @return The revision, or null if the value isn't [id, policy].
affresco::json morphKeyRevision(const affresco::json& step) {
	if(!step.is_array() || step.size() != 2u || !step[0].is_string()) return nullptr;
	return {{"author", "user"}, {"set", {{"#" + step[0].get<std::string>() + "/morph", step[1]}}}};
}

/// Runs a change to both screens: a revision, an action or a "morph" key.
/// @param twins The windows.
/// @param step The step.
/// @return Whether the step was one of these.
bool change(Twins& twins, const affresco::json& step) {
	if(step.contains("revision") && step["revision"].is_object()) {
		const std::string revision = step["revision"].dump();
		revise(twins.on, revision);
		revise(twins.off, revision);
	} else if(step.contains("action") && step["action"].is_string()) {
		const affresco::json& event = step.contains("event") ? step["event"] : affresco::json::object();
		act(twins.on, step["action"].get<std::string>(), event.dump());
		act(twins.off, step["action"].get<std::string>(), event.dump());
	} else if(const affresco::json revision = morphKeyRevision(step.value("morph", affresco::json()));
	          !revision.is_null()) {
		revise(twins.on, revision.dump());
		revise(twins.off, revision.dump());
	} else {
		return false;
	}
	return true;
}

/// Runs what drives the morph on the window with Morph on: a capture, holding, scrubbing or releasing it.
/// @param morph The morph.
/// @param step The step.
void drive(affresco::Morph& morph, const affresco::json& step) {
	static constexpr std::array causes = {affresco::MorphCause::Revision, affresco::MorphCause::Appearance,
	                                      affresco::MorphCause::State,    affresco::MorphCause::Navigation,
	                                      affresco::MorphCause::Scrub,    affresco::MorphCause::Lens};
	if(step.contains("capture") && step["capture"].is_number_unsigned())
		morph.capture(causes[step["capture"].get<std::uint64_t>() % causes.size()]);
	else if(step.contains("hold")) morph.hold();
	else if(step.contains("progress") && step["progress"].is_number())
		morph.setProgress(step["progress"].get<double>());
	else if(step.contains("release")) morph.release();
}

/// Tells whether no statistic went down.
/// @param was Statistics read before.
/// @param now Statistics read after.
/// @return true if every one is at least what it was.
bool noneDecreased(const affresco::MorphStatistics& was, const affresco::MorphStatistics& now) {
	return now.captures >= was.captures && now.morphs >= was.morphs && now.participants >= was.participants &&
	       now.movers >= was.movers && now.flights >= was.flights && now.enters >= was.enters &&
	       now.exits >= was.exits && now.textFades >= was.textFades && now.lookBlends >= was.lookBlends &&
	       now.crossFades >= was.crossFades && now.frames >= was.frames && now.skipped >= was.skipped;
}

/// Runs one step of the script, then reads the statistics.
/// @param twins The windows.
/// @param step The step.
void runStep(Twins& twins, const affresco::json& step) {
	if(!step.is_object()) return;
	if(step.contains("wait") && step["wait"].is_number()) wait(twins, step["wait"].get<double>());
	else if(change(twins, step)) {
		twins.on.window->render();
		twins.off.window->render();
	} else drive(twins.on.window->morph(), step);
	const affresco::MorphStatistics& now = twins.on.window->morph().statistics();
	if(!noneDecreased(twins.last, now)) affresco::fuzz::broken("Morph's statistics never decrease");
	twins.last = now;
	if(twins.off.window->morph().running()) affresco::fuzz::broken("a window with Morph off never morphs");
}

} // namespace

/// libFuzzer's entry point: runs the input's script on two windows, Morph on and off, and compares them settled.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	const affresco::json input = affresco::fuzz::untrusted(affresco::fuzz::text(data, size));
	if(!input.is_object()) return 0;
	const affresco::json steps = input.value("steps", affresco::json::array());
	if(!steps.is_array()) return 0;
	const std::string document =
	    input.contains("screen") && input["screen"].is_object() ? input["screen"].dump() : std::string(builtInScreen);
	Twins twins;
	if(!twins.on.load(document, true) || !twins.off.load(document, false)) return 0;
	twins.last = twins.on.window->morph().statistics();
	std::size_t ran = 0;
	for(const affresco::json& step : steps) {
		if(++ran > 64u) break;
		runStep(twins, step);
	}
	twins.on.window->morph().release();
	for(int run = 0; run < affresco::test::morphLimitFrames && twins.on.window->morph().running(); ++run)
		wait(twins, affresco::test::frameMs); // both clocks together, so their timers run alike
	if(twins.on.window->morph().running()) affresco::fuzz::broken("a morph settles once nothing holds it");
	wait(twins, 0.0);
	if(affresco::test::panelsOf(*twins.on.window) != affresco::test::panelsOf(*twins.off.window))
		affresco::fuzz::broken("settled, a window with Morph on shows the panels it shows with Morph off");
	return 0;
}
