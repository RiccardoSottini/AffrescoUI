/// @file
/// Fuzzes lenses: a script of data changes, revisions, lens switches, edits through a lens, time steps and `shape`
/// overrides, over a small app (a data model, a repeat grouped by an outer repeat, a placed state list and a computed
/// list with no identity), run on two headless windows: one the script views through lenses, with Morph on, and a
/// twin that is never lensed, with Morph off. A lens is the person's view only. So:
/// - nothing crashes, and every update gives what a full pass gives (AFFRESCOUI_VERIFY_UPDATES=1);
/// - the two documents are always the same: a lens never changes the document;
/// - an edit through a lens writes at most one field of one record or of one placed state-list item, through the
///   model's checks: what it wrote fits the model, and a refused edit changes nothing. The twin is then given the same
///   one field, through the app's own write;
/// - a revision that names the lens layer's own function or step (`lensItems`, `lensSet`) changes no data;
/// - shapes are stable: the same document gives the same shapes, asked twice or of a second runtime;
/// - once every lens is cleared and the morph settled, the two windows' panels, data and state are the same.
///
/// The input is a JSON object: "steps", a list of at most 64 steps, and optionally "screen", a screen document in place
/// of the built-in one. A step is an object with one of these keys:
/// - "action": a name, with "event" its event (an object), run on both screens;
/// - "revision": a revision, applied to both;
/// - "shape": [id, value], a revision setting that node's `shape` key on both;
/// - "smuggle": 0 to 5, a revision on both that names `lensItems` in a text (as written or escaped), `lensSet` in an
///   action or a computed `run` (then runs that action), or `lensOf` or `lensItem` on a node;
/// - "lens": [collection, lens, mapping], on the lensed screen: the collection is an index into the collections of the
///   document, or an address; the lens a name ("lens.board", "" for none); the mapping, role to field;
/// - "clear": any value, every lens of the lensed screen cleared;
/// - "drag": [x1, y1, x2, y2] or "click": [x, y], the person's pointer on the lensed window;
/// - "wait": milliseconds, 0 to 300: both clocks advance and both windows draw a frame per 16 ms.

#include "Fuzz.hpp"

#include "Headless.hpp"
#include "MorphTwins.hpp" // tests/unit

#include <affresco/affresco.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/format/Shapes.hpp>
#include <affresco/vcs/Repository.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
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

/// The app scripts run on when they bring none: tasks (a data model) on a board grouped by status, notes (a placed
/// state list, keyed), the open tasks (a computed list with no key), and the writes the app itself makes.
constexpr const char* builtInScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"window": { "width": 640, "height": 400 },
	"models": {
		"tasks": {
			"fields": {
				"title": { "type": "string", "required": true, "maxLength": 60 },
				"status": { "type": "enum", "values": ["todo", "doing", "done"], "default": "todo" },
				"due": { "type": "date" },
				"points": { "type": "integer", "minimum": 0, "maximum": 13 }
			},
			"seed": [
				{ "id": "t1", "title": "Plan", "status": "todo", "due": "2026-12-01", "points": 3 },
				{ "id": "t2", "title": "Build", "status": "doing", "due": "2026-12-03", "points": 8 },
				{ "id": "t3", "title": "Test", "status": "todo", "due": "2026-12-03", "points": 5 },
				{ "id": "t4", "title": "Ship", "status": "done", "due": "2026-12-09", "points": 1 },
				{ "id": "t5", "title": "Write", "status": "doing", "points": 2 }
			]
		}
	},
	"state": {
		"lanes": [ { "key": "todo", "name": "To do" }, { "key": "doing", "name": "Doing" },
		           { "key": "done", "name": "Done" } ],
		"notes": [ { "id": "n1", "title": "Call", "day": "2026-12-02", "who": "Ada" },
		           { "id": "n2", "title": "Book", "day": "2026-12-04", "who": "Lin" },
		           { "id": "n3", "title": "Pay", "day": "2026-12-04", "who": "Ada" } ]
	},
	"computed": { "open": "{{filter(data.tasks, it.status != 'done')}}" },
	"actions": {
		"setStatus": [ { "update": "tasks", "id": "{{event.id}}", "fields": { "status": "{{event.v}}" } } ],
		"setDue": [ { "update": "tasks", "id": "{{event.id}}", "fields": { "due": "{{event.v}}" } } ],
		"add": [ { "insert": "tasks", "value": { "title": "{{event.v}}" } } ],
		"drop": [ { "delete": "tasks", "id": "{{event.id}}" } ],
		"patch": [ { "update": "tasks", "id": "{{event.id}}", "fields": "{{event.fields}}" } ],
		"note": [ { "push": "state.notes", "value": { "id": "{{event.id}}", "title": "{{event.v}}" } } ],
		"notes": [ { "set": "state.notes", "to": "{{event.v}}" } ]
	},
	"root": { "id": "root", "type": "column", "padding": 8, "gap": 8, "children": [
		{ "type": "row", "id": "board", "gap": 8, "height": 160, "children": [
			{ "type": "column", "id": "lane", "width": 150, "gap": 4,
			  "repeat": { "for": "lane", "in": "state.lanes", "key": "{{lane.key}}" }, "children": [
				{ "type": "label", "text": "{{lane.name}}" },
				{ "type": "label", "id": "task", "height": 20, "text": "{{task.title}}",
				  "repeat": { "for": "task", "in": "{{filter(data.tasks, it.status == lane.key)}}",
				              "key": "{{task.id}}" } }
			] }
		] },
		{ "type": "row", "id": "notes", "gap": 4, "height": 24, "children": [
			{ "type": "label", "id": "noteLabel", "width": 80, "text": "{{note.title}}",
			  "repeat": { "for": "note", "in": "state.notes", "key": "{{note.id}}" } }
		] },
		{ "type": "column", "id": "open", "gap": 2, "children": [
			{ "type": "label", "text": "{{item.title}}", "repeat": { "for": "item", "in": "computed.open" } }
		] }
	] }
})json";

/// The revisions "smuggle" tries: the lens layer's function in a text (escaped too), its step in an action (or
/// computed), its markers on a node.
constexpr auto smuggled = std::to_array<const char*>(
    {R"({"author": "agent", "set": {"#open/children/0/text": "{{length(lensItems('/root/children/0'))}}"}})",
	 R"({"author": "agent", "add": {"/actions/smuggled": [{"lensSet": {"identity": "t1", "field": "title", "value": "x"}}]}})",
	 R"({"author": "agent", "set": {"#board/lensOf": "/root/children/0"}})",
	 R"({"author": "agent", "set": {"#noteLabel/lensItem": "n1"}})",
	 R"({"author": "agent", "set": {"#open/children/0/text": "{{length(\u006censItems('/root/children/0'))}}"}})",
	 R"({"author": "agent", "add": {"/actions/smuggled": [{"run": "{{'lens' + 'Set'}}"}]}})"});

/// A screen built on a headless window.
struct Side {
	affresco::detail::ManualClock clock{};                                                              ///< Its time.
	std::unique_ptr<affresco::Window> window = affresco::detail::createHeadlessWindow(640, 400, clock); ///< Its window.
	std::unique_ptr<affresco::Screen> screen{}; ///< The screen, once loaded.
	affresco::Connection listening{};           ///< Its errors, watched for a failed update check.

	/// Loads and builds a screen.
	/// @param document The screen document.
	/// @param morph Whether Morph is on.
	/// @return false if the document is refused.
	bool load(const std::string& document, bool morph) {
		try {
			screen = std::make_unique<affresco::Screen>(affresco::Screen::fromString(document));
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

	/// The app's records, as `data` reads them.
	/// @return Collection to records.
	[[nodiscard]] affresco::json data() const { return affresco::json::parse(screen->dataJson()); }
};

/// What a shape is, as two runs compare it: every part of it, in order.
/// @param shape The shape.
/// @return It, as JSON.
affresco::json described(const affresco::format::Shape& shape) {
	affresco::json fields = affresco::json::array();
	for(const affresco::format::ShapeField& field : shape.fields)
		fields.push_back({field.name, static_cast<int>(field.type), field.values, field.role});
	affresco::json group = nullptr;
	if(shape.group) group = {shape.group->field, shape.group->labels};
	affresco::json roles = affresco::json::object();
	for(const auto& [role, field] : shape.roles) roles[role] = field;
	return {shape.address, static_cast<int>(shape.kind), shape.count, fields, roles, group, shape.identity,
	        shape.record};
}

/// A document's collections, from a runtime of its own (not the screens the script runs on): their shapes, and
/// their addresses for the "lens" steps.
struct Probe {
	affresco::format::Rules rules{};       ///< The format's rules.
	affresco::detail::ManualClock clock{}; ///< Its window's time.
	std::unique_ptr<affresco::Window> window = affresco::detail::createHeadlessWindow(640, 400, clock); ///< Its window.
	affresco::vcs::Repository repository;               ///< The document.
	affresco::format::Runtime runtime{repository, "."}; ///< Its panels and records.

	/// Builds a document.
	/// @param document It, parsed.
	explicit Probe(const affresco::json& document) : repository(rules, document) { runtime.build(*window); }

	/// The shapes of its collections now.
	/// @return Each one's description (described()), in document order.
	[[nodiscard]] affresco::json shapes() const {
		affresco::json out = affresco::json::array();
		for(const affresco::format::Collection& collection : runtime.collections())
			out.push_back(described(collection.shape));
		return out;
	}
};

/// The two screens and what the script shares.
struct Twins {
	Side lensed;                          ///< Viewed through lenses, with Morph on.
	Side twin;                            ///< Never lensed, Morph off.
	std::vector<std::string> addresses{}; ///< The document's collections' addresses, for "lens" steps by index.
};

/// Advances both clocks and draws both windows, a frame per 16 ms.
/// @param twins The windows.
/// @param ms How long, cut to 0 to 300.
void wait(Twins& twins, double ms) {
	ms = ms > 0.0 ? std::min(ms, 300.0) : 0.0; // NaN too: no time
	do {
		const double step = ms < affresco::test::frameMs ? ms : affresco::test::frameMs;
		twins.lensed.clock.advance(step);
		twins.twin.clock.advance(step);
		twins.lensed.window->render();
		twins.twin.window->render();
		ms -= step;
	} while(ms > 0.0);
}

/// The fields of a record or state-list item that differ between two versions of it, `updated` left out.
/// @param before The item before.
/// @param after The item after.
/// @return Their names.
std::vector<std::string> changedFields(const affresco::json& before, const affresco::json& after) {
	std::vector<std::string> changed;
	for(const auto& [name, value] : after.items())
		if(name != "updated" && (!before.contains(name) || before[name] != value)) changed.push_back(name);
	for(const auto& [name, value] : before.items())
		if(!after.contains(name)) changed.push_back(name);
	return changed;
}

/// The one item two versions of a list differ in, by position, after checking they differ in at most one field of
/// one item and have the same items.
/// @param before The list before.
/// @param after The list after.
/// @return The item's position and the field, or std::nullopt if they are the same.
std::optional<std::pair<std::size_t, std::string>> oneFieldChanged(const affresco::json& before,
                                                                   const affresco::json& after) {
	if(!before.is_array() || !after.is_array() || before.size() != after.size())
		affresco::fuzz::broken("an edit through a lens adds or removes no item");
	std::optional<std::pair<std::size_t, std::string>> found;
	for(std::size_t i = 0; i < before.size(); ++i) {
		const std::vector<std::string> fields = changedFields(before[i], after[i]);
		if(fields.empty()) continue;
		if(found || fields.size() > 1u) affresco::fuzz::broken("an edit through a lens writes one field of one item");
		found = std::pair{i, fields.front()};
	}
	return found;
}

/// Whether a task's fields fit the built-in app's model: what an edit through a lens wrote went through its checks.
/// @param task A record of "tasks".
/// @return true if every field it has fits.
bool fitsTaskModel(const affresco::json& task) {
	const auto text = [&](const char* name) {
		return !task.contains(name) || task[name].is_null() || task[name].is_string();
	};
	if(!task.contains("title") || !task["title"].is_string()) return false;
	if(task.contains("status") && !task["status"].is_null()) {
		const affresco::json& status = task["status"];
		if(status != "todo" && status != "doing" && status != "done") return false;
	}
	if(task.contains("points") && !task["points"].is_null()) {
		const affresco::json& points = task["points"];
		if(!points.is_number_integer() || points.get<long long>() < 0 || points.get<long long>() > 13) return false;
	}
	return text("due");
}

/// Checks what the person's pointer on the lensed window wrote, and gives the twin the same one field through the
/// app's own writes: a record's field with "patch", a placed state list with "notes".
/// @param twins The screens.
/// @param dataBefore The lensed screen's records before the pointer.
/// @param notesBefore Its notes before.
void mirrorEdit(Twins& twins, const affresco::json& dataBefore, const affresco::json& notesBefore) {
	const affresco::json dataAfter = twins.lensed.data();
	const affresco::json notesAfter =
	    affresco::json::parse(twins.lensed.screen->stateJson()).value("notes", affresco::json());
	const bool builtIn = dataBefore.contains("tasks");
	if(builtIn) {
		const std::optional<std::pair<std::size_t, std::string>> task =
		    oneFieldChanged(dataBefore["tasks"], dataAfter.value("tasks", affresco::json()));
		const bool noteChanged = notesBefore != notesAfter;
		if(task && noteChanged) affresco::fuzz::broken("an edit through a lens writes one field of one item");
		if(task) {
			const affresco::json& record = dataAfter["tasks"][task->first];
			if(!fitsTaskModel(record)) affresco::fuzz::broken("an edit through a lens goes through the model's checks");
			const affresco::json event = {{"id", record["id"]},
			                              {"fields", {{task->second, record.value(task->second, affresco::json())}}}};
			twins.twin.act("patch", event.dump());
		}
		if(noteChanged) {
			static_cast<void>(oneFieldChanged(notesBefore, notesAfter));
			twins.twin.act("notes", affresco::json({{"v", notesAfter}}).dump());
		}
	}
	if(!builtIn && dataBefore != dataAfter) // a screen of the input's own: no write of its own to mirror with
		affresco::fuzz::broken("an edit through a lens of an app with no data model writes no record");
}

/// Runs the person's pointer on the lensed window: a drag or a click, then checks and mirrors what it wrote.
/// @param twins The screens.
/// @param step The step.
void point(Twins& twins, const affresco::json& step) {
	const affresco::json& at = step.contains("drag") ? step["drag"] : step["click"];
	const std::size_t needed = step.contains("drag") ? 4u : 2u;
	if(!at.is_array() || at.size() != needed ||
	   !std::ranges::all_of(at, [](const affresco::json& v) { return v.is_number(); }))
		return;
	const auto coordinate = [&](std::size_t i) { return std::clamp(at[i].get<float>(), -10.0f, 700.0f); };
	const affresco::Vec2 from{coordinate(0), coordinate(1)};
	const affresco::Vec2 to = needed == 4u ? affresco::Vec2{coordinate(2), coordinate(3)} : from;
	const affresco::json dataBefore = twins.lensed.data();
	const affresco::json notesBefore =
	    affresco::json::parse(twins.lensed.screen->stateJson()).value("notes", affresco::json());
	affresco::Window& window = *twins.lensed.window;
	window.routeMouseMove(from);
	window.routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, {}, from});
	for(int i = 1; i <= 4; ++i) {
		const float along = static_cast<float>(i) / 4.0f;
		window.routeMouseMove({from.x + (to.x - from.x) * along, from.y + (to.y - from.y) * along});
	}
	window.routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, {}, to});
	window.render();
	mirrorEdit(twins, dataBefore, notesBefore);
}

/// Chooses a lens for a collection of the lensed screen.
/// @param twins The screens.
/// @param lens The step's [collection, lens, mapping].
void chooseLens(Twins& twins, const affresco::json& lens) {
	if(!lens.is_array() || lens.size() < 2u || !lens[1].is_string()) return;
	std::string address;
	if(lens[0].is_number_unsigned() && !twins.addresses.empty())
		address = twins.addresses[lens[0].get<std::uint64_t>() % twins.addresses.size()];
	else if(lens[0].is_string()) address = lens[0].get<std::string>();
	else return;
	const affresco::json mapping = lens.size() > 2u ? lens[2] : affresco::json::object();
	static_cast<void>(twins.lensed.screen->setLens(address, lens[1].get<std::string>(), mapping));
	twins.lensed.window->render();
}

/// Clears every lens of the lensed screen.
/// @param twins The screens.
void clearLenses(Twins& twins) {
	for(const affresco::format::LensChoice& choice : twins.lensed.screen->lenses())
		static_cast<void>(twins.lensed.screen->setLens(choice.address, ""));
	if(!twins.lensed.screen->lenses().empty()) affresco::fuzz::broken("clearing a lens leaves none");
	twins.lensed.window->render();
}

/// Applies a revision that names the lens layer to both screens: whatever they answer, no data changes, and the
/// action it may have added changes none either.
/// @param twins The screens.
/// @param which Which one (smuggled).
void smuggle(const Twins& twins, std::uint64_t which) {
	const std::string revision = smuggled[which % std::size(smuggled)];
	const affresco::json before = twins.lensed.data();
	const bool applied = twins.lensed.revise(revision);
	if(twins.twin.revise(revision) != applied) affresco::fuzz::broken("both screens answer a revision alike");
	twins.lensed.act("smuggled", "{}");
	twins.twin.act("smuggled", "{}");
	if(twins.lensed.data() != before) affresco::fuzz::broken("a document can't write through the lens layer");
}

/// Runs a change to both screens: an action, a revision or a `shape` key.
/// @param twins The screens.
/// @param step The step.
/// @return Whether the step was one of these.
bool change(const Twins& twins, const affresco::json& step) {
	if(step.contains("action") && step["action"].is_string()) {
		const std::string name = step["action"].get<std::string>();
		const std::string event = step.contains("event") && step["event"].is_object() ? step["event"].dump() : "{}";
		twins.lensed.act(name, event);
		twins.twin.act(name, event);
	} else if(step.contains("revision") && step["revision"].is_object()) {
		const std::string revision = step["revision"].dump();
		if(twins.lensed.revise(revision) != twins.twin.revise(revision))
			affresco::fuzz::broken("a lens changes no revision's answer");
	} else if(step.contains("shape") && step["shape"].is_array() && step["shape"].size() == 2u &&
	          step["shape"][0].is_string()) {
		const affresco::json revision = {
		    {"author", "user"}, {"set", {{"#" + step["shape"][0].get<std::string>() + "/shape", step["shape"][1]}}}};
		if(twins.lensed.revise(revision.dump()) != twins.twin.revise(revision.dump()))
			affresco::fuzz::broken("a lens changes no revision's answer");
	} else if(step.contains("smuggle") && step["smuggle"].is_number_unsigned()) {
		smuggle(twins, step["smuggle"].get<std::uint64_t>());
	} else {
		return false;
	}
	return true;
}

/// Runs one step of the script, then checks the two documents are still the same.
/// @param twins The screens.
/// @param step The step.
void runStep(Twins& twins, const affresco::json& step) {
	if(!step.is_object()) return;
	if(step.contains("wait") && step["wait"].is_number()) wait(twins, step["wait"].get<double>());
	else if(change(twins, step)) wait(twins, 0.0);
	else if(step.contains("lens")) chooseLens(twins, step["lens"]);
	else if(step.contains("clear")) clearLenses(twins);
	else if(step.contains("drag") || step.contains("click")) point(twins, step);
	if(twins.lensed.screen->documentJson() != twins.twin.screen->documentJson())
		affresco::fuzz::broken("a lens never changes the document");
}

/// The state the document declares, as a screen holds it now: the keys a lens's own view state never adds to.
/// @param side The screen.
/// @param declared The document's "state" keys.
/// @return Those keys' values.
affresco::json declaredState(const Side& side, const affresco::json& declared) {
	const affresco::json state = affresco::json::parse(side.screen->stateJson());
	affresco::json out = affresco::json::object();
	for(const auto& [key, value] : declared.items())
		if(state.contains(key)) out[key] = state[key];
	return out;
}

/// Checks shapes are stable: asked twice, and of a second runtime, the document gives the same ones.
/// @param document The document.
/// @return The first probe's collections' addresses.
std::vector<std::string> stableAddresses(const affresco::json& document) {
	try {
		const Probe probe(document);
		const affresco::json shapes = probe.shapes();
		if(probe.shapes() != shapes) affresco::fuzz::broken("a collection's shape is the same when asked again");
		if(Probe(document).shapes() != shapes) affresco::fuzz::broken("the same document gives the same shapes");
		std::vector<std::string> addresses;
		for(const affresco::json& shape : shapes) addresses.push_back(shape[0].get<std::string>());
		return addresses;
	} catch(const affresco::DocumentError&) {
		return {}; // refused by the probe as by the screens
	}
}

/// Lets the lensed screen's morph settle, then compares it with its twin: the same panels, records and declared state.
/// @param twins The screens, every lens cleared.
/// @param document The screen document both loaded.
void compareSettled(Twins& twins, const affresco::json& document) {
	for(int run = 0; run < affresco::test::morphLimitFrames && twins.lensed.window->morph().running(); ++run)
		wait(twins, affresco::test::frameMs); // both clocks together, so their timers run alike
	if(twins.lensed.window->morph().running()) affresco::fuzz::broken("a lens's morph settles");
	wait(twins, 0.0);
	if(affresco::test::panelsOf(*twins.lensed.window) != affresco::test::panelsOf(*twins.twin.window))
		affresco::fuzz::broken("with every lens cleared, the app shows the panels of its twin, never lensed");
	if(twins.lensed.data() != twins.twin.data()) affresco::fuzz::broken("a lens's edits are the app's own writes");
	const affresco::json declared = document.value("state", affresco::json::object());
	if(declared.is_object() && declaredState(twins.lensed, declared) != declaredState(twins.twin, declared))
		affresco::fuzz::broken("a lens's edits are the app's own state");
}

} // namespace

/// libFuzzer's entry point: runs the input's script on the lensed screen and its twin, clears every lens, and
/// compares them settled.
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
	Twins twins;
	if(!twins.lensed.load(document.dump(), true) || !twins.twin.load(document.dump(), false)) return 0;
	twins.addresses = stableAddresses(document);
	std::size_t ran = 0;
	for(const affresco::json& step : steps) {
		if(++ran > 64u) break;
		runStep(twins, step);
	}
	clearLenses(twins);
	compareSettled(twins, document);
	return 0;
}
