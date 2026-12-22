/// @file
/// Fuzzes forms: a script of widths, revisions that add, change and remove forms, pins, actions and time steps, over
/// a small app with three forms, run on two headless windows: one the script resizes and pins, with Morph on, and a
/// twin that keeps its size and is never pinned by hand, with Morph off. A form is a view of the same state. So:
/// - nothing crashes, a document is either taken or refused with a DocumentError, and every update gives what a full
///   pass gives (AFFRESCOUI_VERIFY_UPDATES=1);
/// - the two documents are always the same, and so are their state and records: a width or a pin never changes
///   the document or the data, and a revision gets the same answer whatever form is shown;
/// - the form shown is always "full" or one of the document's forms;
/// - the choice is stable for a width: asked again it is the same, and a second screen built from the same document
///   and state at the same size chooses the same form (while nothing is pinned);
/// - a pin of a form the document has shows it; a pin of one it hasn't is refused and changes nothing;
/// - once unpinned, at the twin's size and with the morph settled, the two windows show the same panels.
///
/// The input is a JSON object: "steps", a list of at most 64 steps, and optionally "screen", a screen document in place
/// of the built-in one. A step is an object with one of these keys:
/// - "width": a width (and "height", a height), the resized window's new size, cut to 40 to 2400;
/// - "revision": a revision, applied to both;
/// - "form": [name, when, node], a revision on both setting `/forms/<name>` to that `when` (null: none) and one of
///   the target's nodes (an index into formNodes) or, given an object, that node;
/// - "drop": a name, a revision on both removing `/forms/<name>`;
/// - "pin": a form's name, "auto" or anything else, chosen on the resized screen as the person would;
/// - "action": a name, with "event" its event (an object), run on both screens;
/// - "wait": milliseconds, 0 to 300: both clocks advance and both windows draw a frame per 16 ms.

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
#include <string>
#include <utility>

/// Silences the log and turns verify mode on before the first input.
/// @return 0.
extern "C" int LLVMFuzzerInitialize(int* /*argc*/, char*** /*argv*/) {
	affresco::fuzz::silenceLog();
	::setenv("AFFRESCOUI_VERIFY_UPDATES", "1", 1); // every screen made checks its updates
	return 0;
}

namespace {

/// The app scripts run on when they bring none: a count, a keyed list and a choice, shown in full, as `compact`
/// (700 wide at most), as `mini` (380 at most) and as `focus` (only when pinned), the forms sharing their parts' ids.
/// The title shows the form's name, so the panels say which form is shown.
constexpr const char* builtInScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"window": { "width": 900, "height": 400, "minWidth": 40, "minHeight": 40 },
	"state": {
		"count": 0,
		"narrow": 380,
		"items": [ { "id": "a", "title": "One" }, { "id": "b", "title": "Two" }, { "id": "c", "title": "Three" } ]
	},
	"actions": {
		"more": [ { "set": "state.count", "to": "{{state.count + 1}}" } ],
		"add": [ { "push": "state.items", "value": { "id": "{{event.id}}", "title": "{{event.v}}" } } ],
		"narrower": [ { "set": "state.narrow", "to": "{{state.narrow - 100}}" } ],
		"mini": [ { "form": "mini" } ],
		"auto": [ { "form": "auto" } ],
		"nowhere": [ { "form": "nowhere" } ]
	},
	"root": { "id": "root", "type": "column", "padding": 8, "gap": 8, "children": [
		{ "type": "label", "id": "title", "height": 24, "text": "{{form}}: {{state.count}}" },
		{ "type": "row", "id": "list", "gap": 4, "height": 40, "children": [
			{ "type": "label", "id": "item", "width": 120, "text": "{{item.title}}",
			  "repeat": { "for": "item", "in": "state.items", "key": "{{item.id}}" } }
		] },
		{ "type": "label", "id": "more", "height": 28, "text": "More", "onClick": "more" }
	] },
	"forms": {
		"mini": { "when": "{{window.width <= state.narrow}}", "note": "The count only", "node":
			{ "id": "root", "type": "column", "padding": 4, "children": [
				{ "type": "label", "id": "title", "height": 20, "text": "{{form}}: {{state.count}}" },
				{ "type": "label", "id": "more", "height": 20, "text": "+", "onClick": "more" }
			] } },
		"compact": { "when": "{{window.width <= 700}}", "node":
			{ "id": "root", "type": "column", "padding": 4, "gap": 4, "children": [
				{ "type": "label", "id": "title", "height": 20, "text": "{{form}}: {{state.count}}" },
				{ "type": "column", "id": "list", "children": [
					{ "type": "label", "id": "item", "height": 18, "text": "{{item.title}}",
					  "repeat": { "for": "item", "in": "state.items", "key": "{{item.id}}" } }
				] }
			] } },
		"focus": { "note": "Shown only when chosen", "node":
			{ "id": "root", "type": "column", "children": [
				{ "type": "label", "id": "title", "text": "{{form}} {{window.width}}" }
			] } }
	}
})json";

/// The nodes a "form" step may give a form: a small root, one with a repeat, one reading `form` and `window`, one of
/// an unknown type, one with an id twice, a lone label, and nodes that aren't nodes.
constexpr auto formNodes = std::to_array<const char*>({
    R"({"id": "root", "type": "column", "children": [{"type": "label", "id": "title", "text": "{{form}}"}]})",
    R"({"id": "root", "type": "row", "children": [{"type": "label", "id": "item", "width": 50, "text": "{{item.title}}",
        "repeat": {"for": "item", "in": "state.items", "key": "{{item.id}}"}}]})",
    R"({"type": "column", "children": [{"type": "label", "text": "{{form}} {{window.width}}x{{window.height}}"}]})",
    R"({"id": "root", "type": "nonsense"})",
    R"({"id": "root", "type": "column", "children": [{"type": "label", "id": "x"}, {"type": "label", "id": "x"}]})",
    R"({"type": "label", "id": "more", "text": "{{state.count}}", "onClick": "more"})",
    R"(["not", "a", "node"])",
    R"("text")",
});

/// A screen built on a headless window.
struct Side {
	affresco::detail::ManualClock clock{};                  ///< Its time.
	std::unique_ptr<affresco::Window> window{};             ///< Its window, sized as the document says.
	std::unique_ptr<affresco::Screen> screen{};             ///< The screen, once loaded.
	affresco::Connection listening{};                       ///< Its errors, watched for a failed update check.
	std::shared_ptr<int> errors = std::make_shared<int>(0); ///< The errors it reported, counted by its listener.

	/// Loads and builds a screen on a new window.
	/// @param document The screen document.
	/// @param width The window's width.
	/// @param height Its height.
	/// @param morph Whether Morph is on.
	/// @return false if the document is refused.
	bool load(const std::string& document, int width, int height, bool morph) {
		window = affresco::detail::createHeadlessWindow(width, height, clock);
		try {
			screen = std::make_unique<affresco::Screen>(affresco::Screen::fromString(document));
			listening = screen->onError([errors = errors](const std::string& message) {
				++*errors;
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

	/// Applies a revision; a refusal is the document's answer.
	/// @param revision The revision.
	/// @return Whether it was applied.
	bool revise(const std::string& revision) const {
		try {
			return screen->applyRevision(revision);
		} catch(const affresco::DocumentError&) {
			return false; // refused, with a message naming the place
		}
	}

	/// Runs an action; a refusal is the document's answer.
	/// @param name The action.
	/// @param event Its event.
	void act(const std::string& name, const std::string& event) const {
		try {
			screen->runAction(name, window->root(), event);
		} catch(const affresco::DocumentError&) { // NOLINT(bugprone-empty-catch): refused, naming the place
		}
	}

	/// The document, parsed.
	/// @return It.
	[[nodiscard]] affresco::json document() const { return affresco::json::parse(screen->documentJson()); }
};

/// The two screens and what the script knows of the resized one.
struct Twins {
	Side formed;            ///< Resized and pinned, with Morph on.
	Side twin;              ///< Never resized nor pinned by hand, Morph off.
	bool pinned = false;    ///< Whether the formed screen may have a form pinned: then its choice isn't by size.
	int freshChecks = 0;    ///< Second screens built so far: at most freshLimit per input, as each costs a build.
	bool comparable = true; ///< Whether the settled panels can be compared: no `onShow`, `onHide` or `watch`.
};

/// The second screens one input may build to check a choice.
constexpr int freshLimit = 8;

/// Advances both clocks and draws both windows, a frame per 16 ms.
/// @param twins The windows.
/// @param ms How long, cut to 0 to 300.
void wait(Twins& twins, double ms) {
	ms = ms > 0.0 ? std::min(ms, 300.0) : 0.0; // NaN too: no time
	do {
		const double step = ms < affresco::test::frameMs ? ms : affresco::test::frameMs;
		twins.formed.clock.advance(step);
		twins.twin.clock.advance(step);
		twins.formed.window->render();
		twins.twin.window->render();
		ms -= step;
	} while(ms > 0.0);
}

/// Whether a name is one the form shown may have: "full", or a form of the document.
/// @param document The document.
/// @param name The form shown.
/// @return true if it may be shown.
bool isForm(const affresco::json& document, const std::string& name) {
	if(name == "full") return true;
	const auto forms = document.find("forms");
	return forms != document.end() && forms->is_object() && forms->contains(name);
}

/// The document a second screen is built from: the live one, its state the live state, keys an action added
/// included.
/// @param side The screen.
/// @return The document.
affresco::json withLiveState(const Side& side) {
	affresco::json document = side.document();
	const affresco::json state = affresco::json::parse(side.screen->stateJson());
	if(!state.is_object()) return document;
	if(!document.contains("state") || !document["state"].is_object()) document["state"] = affresco::json::object();
	for(const auto& [key, value] : state.items()) document["state"][key] = value;
	return document;
}

/// Checks the resized screen's choice: a form it may show, the same when asked again and, while nothing is pinned,
/// the one a second screen built from the same document and state at the same size chooses.
/// @param twins The screens.
void checkChoice(Twins& twins) {
	const affresco::json document = twins.formed.document();
	const std::string shown = twins.formed.screen->form();
	if(!isForm(document, shown)) affresco::fuzz::broken("the form shown is full or one of the document's");
	twins.formed.window->render();
	if(twins.formed.screen->form() != shown) affresco::fuzz::broken("the choice is the same when asked again");
	if(twins.pinned || document.contains("models") || twins.freshChecks >= freshLimit) return;
	++twins.freshChecks;
	Side fresh;
	const int width = twins.formed.window->width();
	const int height = twins.formed.window->height();
	if(!fresh.load(withLiveState(twins.formed).dump(), width, height, false)) {
		// A node is checked when it is first applied (the root, a screen, an overlay, a form alike), so a second
		// screen may refuse what the first took only for an error the first met and reported too
		if(*twins.formed.errors == 0) affresco::fuzz::broken("a document a screen took, another screen takes");
		return;
	}
	fresh.window->setSize(width, height); // the document's own size, if it has one, set back to the one compared
	fresh.window->render();
	if(fresh.screen->form() != shown) affresco::fuzz::broken("the same document, state and size choose the same form");
}

/// A JSON pointer's token for a name (RFC 6901): '~' and '/' escaped.
/// @param name The name.
/// @return The token.
std::string pointerToken(const std::string& name) {
	std::string out;
	for(const char c : name) {
		if(c == '~') out += "~0";
		else if(c == '/') out += "~1";
		else out += c;
	}
	return out;
}

/// The revision a "form" step makes: `/forms/<name>` set to a `when` and a node.
/// @param form The step's [name, when, node].
/// @return The revision, or null if the step isn't one.
affresco::json formRevision(const affresco::json& form) {
	if(!form.is_array() || form.size() < 3u || !form[0].is_string()) return nullptr;
	affresco::json value = affresco::json::object();
	if(!form[1].is_null()) value["when"] = form[1];
	if(form[2].is_number_unsigned())
		value["node"] = affresco::json::parse(formNodes[form[2].get<std::uint64_t>() % std::size(formNodes)]);
	else value["node"] = form[2];
	return {{"author", "agent"}, {"set", {{"/forms/" + pointerToken(form[0].get<std::string>()), value}}}};
}

/// Applies a revision to both screens, which answer it alike.
/// @param twins The screens.
/// @param revision The revision.
void reviseBoth(const Twins& twins, const affresco::json& revision) {
	const std::string text = revision.dump();
	if(twins.formed.revise(text) != twins.twin.revise(text))
		affresco::fuzz::broken("a revision gets the same answer whatever form is shown");
}

/// Runs an action on both screens. An action with a `form` step pins: the choice is no longer by size.
/// @param twins The screens.
/// @param step The step.
void actBoth(Twins& twins, const affresco::json& step) {
	const std::string name = step["action"].get<std::string>();
	const std::string event = step.contains("event") && step["event"].is_object() ? step["event"].dump() : "{}";
	const affresco::json actions = twins.formed.document().value("actions", affresco::json::object());
	if(actions.is_object() && actions.contains(name) && actions[name].dump().contains("\"form\"")) twins.pinned = true;
	twins.formed.act(name, event);
	twins.twin.act(name, event);
}

/// Pins a form on the resized screen, as the person would: a form of the document is shown, "auto" goes back to the
/// choice by size, and anything else is refused and changes nothing.
/// @param twins The screens.
/// @param name The step's value.
void pin(Twins& twins, const affresco::json& name) {
	if(!name.is_string()) return;
	const std::string form = name.get<std::string>();
	const std::string before = twins.formed.screen->form();
	const bool known = form == "auto" || isForm(twins.formed.document(), form);
	const bool chosen = twins.formed.screen->setForm(form);
	if(chosen != known) affresco::fuzz::broken("a pin is taken exactly when it names auto or a form there is");
	twins.formed.window->render();
	if(!chosen && twins.formed.screen->form() != before) affresco::fuzz::broken("a refused pin changes nothing");
	if(chosen && form != "auto" && twins.formed.screen->form() != form) affresco::fuzz::broken("a pin shows its form");
	twins.pinned = chosen ? form != "auto" : twins.pinned;
}

/// Resizes the resized screen's window and checks its choice.
/// @param twins The screens.
/// @param step The step: its "width", and its "height" if it has one.
void resize(Twins& twins, const affresco::json& step) {
	const auto cut = [](const affresco::json& value, int otherwise) {
		return value.is_number() ? static_cast<int>(std::clamp(value.get<double>(), 40.0, 2400.0)) : otherwise;
	};
	affresco::Window& window = *twins.formed.window;
	window.setSize(cut(step["width"], window.width()), cut(step.value("height", affresco::json()), window.height()));
	window.render();
	checkChoice(twins);
}

/// Runs one step of the script on both screens.
/// @param twins The screens.
/// @param step The step.
/// @return true if it was a step the script knows.
bool dispatch(Twins& twins, const affresco::json& step) {
	if(!step.is_object()) return false;
	if(step.contains("wait") && step["wait"].is_number()) wait(twins, step["wait"].get<double>());
	else if(step.contains("width")) resize(twins, step);
	else if(step.contains("pin")) pin(twins, step["pin"]);
	else if(step.contains("revision") && step["revision"].is_object()) reviseBoth(twins, step["revision"]);
	else if(step.contains("form") && !formRevision(step["form"]).is_null())
		reviseBoth(twins, formRevision(step["form"]));
	else if(step.contains("drop") && step["drop"].is_string())
		reviseBoth(
		    twins,
		    {{"author", "agent"},
			 {"patch", {{{"op", "remove"}, {"path", "/forms/" + pointerToken(step["drop"].get<std::string>())}}}}});
	else if(step.contains("action") && step["action"].is_string()) actBoth(twins, step);
	else return false;
	return true;
}

/// Runs one step of the script, then checks the two documents, states and records are still the same.
/// @param twins The screens.
/// @param step The step.
void runStep(Twins& twins, const affresco::json& step) {
	if(!dispatch(twins, step)) return;
	wait(twins, 0.0);
	if(twins.formed.screen->documentJson() != twins.twin.screen->documentJson())
		affresco::fuzz::broken("a form never changes the document");
	if(twins.formed.screen->stateJson() != twins.twin.screen->stateJson() ||
	   twins.formed.screen->dataJson() != twins.twin.screen->dataJson())
		affresco::fuzz::broken("a form is a view of the same state and records");
	if(!isForm(twins.formed.document(), twins.formed.screen->form()))
		affresco::fuzz::broken("the form shown is full or one of the document's");
}

/// Whether a document's panels may differ between two screens of it for a reason other than forms: steps that run
/// when a panel appears or a value changes, which a form switch starts.
/// @param document The document.
/// @return true if it has none.
bool comparablePanels(const affresco::json& document) {
	const std::string text = document.dump();
	return !text.contains("\"onShow\"") && !text.contains("\"onHide\"") && !text.contains("\"watch\"");
}

/// Unpins both screens, sizes the resized one as its twin, lets the morph settle and compares their panels.
/// @param twins The screens.
void compareSettled(Twins& twins) {
	static_cast<void>(twins.formed.screen->setForm("auto"));
	static_cast<void>(twins.twin.screen->setForm("auto"));
	twins.pinned = false;
	twins.formed.window->setSize(twins.twin.window->width(), twins.twin.window->height());
	wait(twins, 0.0);
	checkChoice(twins);
	for(int run = 0; run < affresco::test::morphLimitFrames && twins.formed.window->morph().running(); ++run)
		wait(twins, affresco::test::frameMs); // both clocks together, so their timers run alike
	if(twins.formed.window->morph().running()) affresco::fuzz::broken("a form's morph settles");
	wait(twins, 0.0);
	if(twins.formed.screen->form() != twins.twin.screen->form())
		affresco::fuzz::broken("at the same size, unpinned, two screens of one document show the same form");
	if(twins.comparable && comparablePanels(twins.formed.document()) &&
	   affresco::test::panelsOf(*twins.formed.window) != affresco::test::panelsOf(*twins.twin.window))
		affresco::fuzz::broken("back at its twin's size and unpinned, the app shows its twin's panels");
}

/// The size a document's window opens at: its "window" section's, within the target's limits, else 900 by 400.
/// @param document The document.
/// @param key "width" or "height".
/// @param otherwise The size without one.
/// @return The size.
int openingSize(const affresco::json& document, const char* key, int otherwise) {
	const affresco::json window = document.value("window", affresco::json::object());
	if(!window.is_object() || !window.contains(key) || !window[key].is_number()) return otherwise;
	return static_cast<int>(std::clamp(window[key].get<double>(), 40.0, 2400.0));
}

} // namespace

/// libFuzzer's entry point: runs the input's script on the resized screen and its twin, unpins and sizes them alike,
/// and compares them settled.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	const affresco::json input = affresco::fuzz::untrusted(affresco::fuzz::text(data, size));
	if(!input.is_object()) return 0;
	const affresco::json steps = input.value("steps", affresco::json::array());
	if(!steps.is_array()) return 0;
	const affresco::json document = input.contains("screen") && input["screen"].is_object()
	                                    ? input["screen"]
	                                    : affresco::json::parse(builtInScreen);
	const int width = openingSize(document, "width", 900);
	const int height = openingSize(document, "height", 400);
	Twins twins;
	twins.comparable = comparablePanels(document);
	if(!twins.formed.load(document.dump(), width, height, true)) {
		if(twins.twin.load(document.dump(), width, height, false))
			affresco::fuzz::broken("a document is refused or taken whatever its window");
		return 0;
	}
	if(!twins.twin.load(document.dump(), width, height, false))
		affresco::fuzz::broken("a document is refused or taken whatever its window");
	checkChoice(twins);
	std::size_t ran = 0;
	for(const affresco::json& step : steps) {
		if(++ran > 64u) break;
		runStep(twins, step);
	}
	compareSettled(twins);
	return 0;
}
