/// @file
/// Fuzzes portals: a script of portals opened and closed on parts and rows, revisions that move, wrap, delete and
/// restore nodes, the person's Sculpt gestures (moves, removals, placements and resizes), list changes (sort, insert,
/// remove, move between lists) and time steps, over a small app or the input's own screen, run on two headless windows:
/// one whose parts the script cuts out into portals, each in a headless window of its own, and a twin that never has a
/// portal. A portal is the person's view only. So, after each step:
/// - nothing crashes, and every update gives what a full pass gives (AFFRESCOUI_VERIFY_UPDATES=1);
/// - the two documents are the same, and so are the two main windows' panels: a portal changes neither;
/// - Runtime::portals() lists the portals the script holds open, in order, each with the part it asked for, and no
///   more than 8;
/// - each live portal shows what a fresh portal of the same part shows, built now in a new window of its size; a
///   portal whose part is gone is one a fresh open refuses; and a plain part's portal shows the types, ids and texts
///   of that part in the main window;
/// - once every portal is closed, a change costs the screen what it costs the twin: no portal's reader is left.
///
/// The input is a JSON object: "steps", a list of at most 64 steps, and optionally "screen", a screen document in
/// place of the built-in one. A step is an object with one of these keys:
/// - "open": [part, item?, [width, height]?]: the part an index into the document's ids or an address ("#id"), the
///   item an index into the identities in its state lists or a value; at most 7 open at once;
/// - "close": an index into the open portals (any value with none open closes an id never given);
/// - "action": a name, with "event" its event (an object), run on both screens;
/// - "revision": a revision, applied to both;
/// - "move": [id, parent, at], "wrap": id, "delete": id: revisions built from the document's ids, applied to both;
/// - "sculpt": [kind, part, ...]: the person's Sculpt gesture on both screens (Screen::sculpt()), each part an index
///   into the ids or an address. Kind 0 to 5 is Move, Tuck, Untuck, Remove, Place or Resize. With "to" a move's
///   place, "into" its new parent and "box" [left, top, width, height] a Place or Resize's box, with "then" an undo
///   right after a gesture that lands. Both screens answer alike, and one that doesn't land changes nothing. One
///   that lands is one revision by the person, and its undo gives the document back;
/// - "undo": any value, "restore": a revision number: both screens' history;
/// - "wait": milliseconds, 0 to 300: the clocks advance and every window draws a frame per 16 ms.

#include "Fuzz.hpp"

#include "Headless.hpp"
#include "MorphTwins.hpp" // tests/unit

#include <affresco/affresco.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <typeinfo>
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

/// The app scripts run on when they bring none: a plain part reading the state, two keyed lists items move between,
/// a list whose items are known by `ref`, a list with no identity, and a component's use; and the list changes the
/// app makes itself.
constexpr const char* builtInScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"window": { "width": 480, "height": 360 },
	"state": {
		"count": 0,
		"todo": [ { "id": "a", "title": "Alpha", "n": 3 }, { "id": "b", "title": "Beta", "n": 1 },
		          { "id": "c", "title": "Gamma", "n": 2 } ],
		"done": [ { "id": "d", "title": "Delta", "n": 5 } ],
		"tickets": [ { "ref": "T-1", "title": "One" }, { "ref": "T-2", "title": "Two" } ],
		"tags": [ "red", "green" ]
	},
	"components": {
		"chip": { "params": { "label": "" },
		          "node": { "type": "label", "height": 20, "text": "{{label}} {{state.count}}" } }
	},
	"actions": {
		"bump": [ { "set": "state.count", "to": "{{state.count + 1}}" } ],
		"sort": [ { "set": "state.todo", "to": "{{sort(state.todo, it.n, event.desc ? 'desc' : 'asc')}}" } ],
		"insert": [ { "push": "state.todo", "value": { "id": "{{event.id}}", "title": "{{event.title}}", "n": 0 } } ],
		"remove": [ { "remove": "state.todo", "at": "{{event.at}}" } ],
		"finish": [
			{ "set": "state.done", "to": "{{concat(state.done, filter(state.todo, it.id == event.id))}}" },
			{ "set": "state.todo", "to": "{{filter(state.todo, it.id != event.id)}}" }
		],
		"reopen": [
			{ "set": "state.todo", "to": "{{concat(state.todo, filter(state.done, it.id == event.id))}}" },
			{ "set": "state.done", "to": "{{filter(state.done, it.id != event.id)}}" }
		],
		"retitle": [ { "set": "state.todo", "to": "{{map(state.todo, it.id == event.id ? merge(it, { title: event.title }) : it)}}" } ],
		"ticket": [ { "push": "state.tickets", "value": { "ref": "{{event.ref}}", "title": "{{event.title}}" } } ],
		"tag": [ { "push": "state.tags", "value": "{{event.v}}" } ]
	},
	"root": { "id": "root", "children": [ { "id": "page", "type": "column", "fill": true, "padding": 8, "gap": 6, "children": [
		{ "id": "header", "type": "row", "height": 28, "gap": 6, "children": [
			{ "id": "counter", "type": "label", "width": 120, "text": "Count {{state.count}}" },
			{ "id": "chip", "use": "chip", "width": 100, "with": { "label": "Live" } }
		] },
		{ "id": "lists", "type": "row", "gap": 8, "height": 160, "children": [
			{ "id": "todo", "type": "column", "width": 140, "gap": 2, "children": [
				{ "id": "task", "type": "row", "height": 22, "repeat": { "for": "task", "in": "state.todo", "key": "{{task.id}}" },
				  "children": [ { "type": "label", "width": 120, "text": "{{task.title}} {{task.n}}" } ] }
			] },
			{ "id": "done", "type": "column", "width": 140, "gap": 2, "children": [
				{ "id": "doneTask", "type": "label", "height": 22, "text": "{{task.title}}",
				  "repeat": { "for": "task", "in": "state.done", "key": "{{task.id}}" } }
			] },
			{ "id": "tickets", "type": "column", "width": 140, "gap": 2, "children": [
				{ "id": "ticket", "type": "label", "height": 22, "text": "{{ticket.ref}} {{ticket.title}}",
				  "repeat": { "for": "ticket", "in": "state.tickets" } }
			] }
		] },
		{ "id": "tags", "type": "row", "gap": 4, "height": 22, "children": [
			{ "id": "tag", "type": "label", "width": 60, "text": "{{tag}}", "repeat": { "for": "tag", "in": "state.tags" } }
		] }
	] } ] }
})json";

/// A screen built on a headless window.
struct Side {
	affresco::detail::ManualClock clock{};                                                              ///< Its time.
	std::unique_ptr<affresco::Window> window = affresco::detail::createHeadlessWindow(480, 360, clock); ///< Its window.
	std::unique_ptr<affresco::Screen> screen{}; ///< The screen, once loaded.
	affresco::Connection listening{};           ///< Its errors, watched for a failed update check.

	/// Loads and builds a screen.
	/// @param document The screen document.
	/// @return false if the document is refused.
	bool load(const std::string& document) {
		try {
			screen = std::make_unique<affresco::Screen>(affresco::Screen::fromString(document));
			listening = screen->onError([](const std::string& message) {
				if(message.starts_with("update check: "))
					affresco::fuzz::broken("a partial update gives what a full one gives");
			});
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
};

/// A portal the script holds open, in a headless window of its own.
struct Live {
	affresco::format::PortalId id = 0;          ///< The portal.
	affresco::format::PortalSpec spec{};        ///< The part it asked for.
	std::unique_ptr<affresco::Window> window{}; ///< Its window, outliving the portal.
};

/// The two screens, the portals of the first, and what the script picks parts from.
struct Twins {
	std::vector<Live> live{};                 ///< The portals open on cut, in the order they were opened (first: their
	                                          ///< windows outlive the screen).
	Side cut;                                 ///< Has portals.
	Side twin;                                ///< Never has one.
	std::vector<std::string> ids{};           ///< The document's node ids, for steps by index.
	std::vector<affresco::json> identities{}; ///< The `id` and `ref` values in its state lists, for items by index.
};

/// The most portals the script holds open: one fewer than an app may have, so a fresh one can still be opened.
constexpr std::size_t mostOpen = 7;

/// Collects the node ids of a document's tree, and of its components.
/// @param value A part of the document.
/// @param out Gets them, once each.
void collectIds(const affresco::json& value, std::set<std::string>& out) {
	if(value.is_object()) {
		if(value.contains("id") && value["id"].is_string()) out.insert(value["id"].get<std::string>());
		for(const auto& [key, child] : value.items())
			if(key != "state" && key != "actions" && key != "computed") collectIds(child, out);
	} else if(value.is_array()) {
		for(const affresco::json& child : value) collectIds(child, out);
	}
}

/// Collects the identities of the items of a document's state lists: their `id`, else their `ref`.
/// @param value A part of the state.
/// @param out Gets them.
void collectIdentities(const affresco::json& value, std::vector<affresco::json>& out) {
	if(value.is_object()) {
		if(value.contains("id") && (value["id"].is_string() || value["id"].is_number())) out.push_back(value["id"]);
		else if(value.contains("ref") && value["ref"].is_string()) out.push_back(value["ref"]);
		for(const auto& [key, child] : value.items()) collectIdentities(child, out);
	} else if(value.is_array()) {
		for(const affresco::json& child : value) collectIdentities(child, out);
	}
}

/// A node id the step names: an index into the document's ids, or an id as written.
/// @param twins The screens.
/// @param which The step's value.
/// @return The id; empty when the step names none.
std::string idOf(const Twins& twins, const affresco::json& which) {
	if(which.is_number_unsigned() && !twins.ids.empty())
		return twins.ids[which.get<std::uint64_t>() % twins.ids.size()];
	if(which.is_string()) return which.get<std::string>();
	return {};
}

/// The side of a window a step asks for, kept between 16 and 640.
/// @param value The step's value.
/// @param fallback What a missing or wrong value gives.
/// @return The side.
float sideOf(const affresco::json& value, float fallback) {
	return value.is_number() ? std::clamp(value.get<float>(), 16.0f, 640.0f) : fallback;
}

/// Opens a portal of a part in a new headless window of the part's frame.
/// @param side The screen.
/// @param spec The part.
/// @return The portal and its window; no window when it was refused.
Live openOn(Side& side, const affresco::format::PortalSpec& spec) {
	Live portal;
	portal.spec = spec;
	portal.window = affresco::detail::createHeadlessWindow(static_cast<int>(spec.frame.x),
	                                                       static_cast<int>(spec.frame.y), side.clock);
	const std::optional<affresco::format::PortalId> id = side.screen->openPortal(spec, *portal.window);
	if(!id) {
		if(side.screen->portalError().empty()) affresco::fuzz::broken("a refused portal says why");
		portal.window.reset();
		return portal;
	}
	if(!side.screen->portalError().empty()) affresco::fuzz::broken("an opened portal has no error");
	portal.id = *id;
	portal.window->render();
	return portal;
}

/// Runs an "open" step.
/// @param twins The screens.
/// @param open The step's [part, item?, [width, height]?].
void open(Twins& twins, const affresco::json& open) {
	if(!open.is_array() || open.empty() || twins.live.size() >= mostOpen) return;
	affresco::format::PortalSpec spec;
	const std::string id = idOf(twins, open[0]);
	spec.address = open[0].is_string() ? id : "#" + id;
	if(open.size() > 1u) {
		if(open[1].is_number_unsigned() && !twins.identities.empty())
			spec.item = twins.identities[open[1].get<std::uint64_t>() % twins.identities.size()];
		else spec.item = open[1];
	}
	const affresco::json size = open.size() > 2u ? open[2] : affresco::json();
	spec.frame = {sideOf(size.is_array() && !size.empty() ? size[0] : affresco::json(), 200.0f),
	              sideOf(size.is_array() && size.size() > 1u ? size[1] : affresco::json(), 120.0f)};
	Live portal = openOn(twins.cut, spec);
	if(portal.window) twins.live.push_back(std::move(portal));
}

/// Runs a "close" step: closes one portal, then its window goes.
/// @param twins The screens.
/// @param which An index into the open portals.
void close(Twins& twins, const affresco::json& which) {
	if(twins.live.empty()) {
		twins.cut.screen->closePortal(0xFFFFFFF0u); // an id never given: ignored
		return;
	}
	const std::size_t at = which.is_number_unsigned() ? which.get<std::uint64_t>() % twins.live.size() : 0u;
	twins.cut.screen->closePortal(twins.live[at].id);
	twins.live.erase(twins.live.begin() + static_cast<std::ptrdiff_t>(at));
}

/// Advances every clock and draws every window, a frame per 16 ms.
/// @param twins The windows.
/// @param ms How long, cut to 0 to 300.
void wait(Twins& twins, double ms) {
	ms = ms > 0.0 ? std::min(ms, 300.0) : 0.0; // NaN too: no time
	do {
		const double step = ms < affresco::test::frameMs ? ms : affresco::test::frameMs;
		twins.cut.clock.advance(step);
		twins.twin.clock.advance(step);
		twins.cut.window->render();
		twins.twin.window->render();
		for(const Live& portal : twins.live) portal.window->render();
		ms -= step;
	} while(ms > 0.0);
}

/// The JSON Pointer of the node with an id, in a document's tree.
/// @param node A node.
/// @param at Its pointer.
/// @param id The id.
/// @return The pointer; empty when no node has it.
std::string pointerOf(const affresco::json& node, const std::string& at, const std::string& id) {
	if(!node.is_object()) return {};
	if(node.value("id", affresco::json()) == id) return at;
	const affresco::json children = node.value("children", affresco::json());
	if(!children.is_array()) return {};
	for(std::size_t i = 0; i < children.size(); ++i) {
		std::string found = pointerOf(children[i], at + "/children/" + std::to_string(i), id);
		if(!found.empty()) return found;
	}
	return {};
}

/// A revision both screens get, built from a step that names nodes: a move (`move`), a delete (`remove`), or a wrap,
/// a JSON Patch adding a column where the node is and moving the node into it.
/// @param twins The screens.
/// @param step The step.
/// @return The revision; null when the step names no node.
affresco::json structural(const Twins& twins, const affresco::json& step) {
	if(step.contains("delete")) {
		const std::string id = idOf(twins, step["delete"]);
		if(id.empty()) return nullptr;
		return {{"author", "user"}, {"message", "Delete"}, {"remove", {"#" + id}}};
	}
	if(step.contains("wrap")) {
		const std::string id = idOf(twins, step["wrap"]);
		const affresco::json document = affresco::json::parse(twins.twin.screen->documentJson());
		const std::string at =
		    id.empty() ? std::string() : pointerOf(document.value("root", affresco::json()), "/root", id);
		const std::size_t slash = at.rfind('/');
		if(at.empty() || slash == std::string::npos || !at.contains("/children/")) return nullptr;
		const std::size_t index = std::stoul(at.substr(slash + 1u));
		const std::string next = at.substr(0, slash + 1u) + std::to_string(index + 1u);
		const affresco::json wrapper = {{"type", "column"}, {"id", id + "Wrap"}, {"children", affresco::json::array()}};
		return {{"author", "user"},
		        {"message", "Wrap"},
		        {"patch",
		         {{{"op", "add"}, {"path", at}, {"value", wrapper}},
		          {{"op", "move"}, {"from", next}, {"path", at + "/children/0"}}}}};
	}
	const affresco::json& move = step["move"];
	if(!move.is_array() || move.size() < 2u) return nullptr;
	const std::string id = idOf(twins, move[0]);
	const std::string parent = idOf(twins, move[1]);
	if(id.empty() || parent.empty()) return nullptr;
	const std::string at = move.size() > 2u && move[2].is_number_unsigned()
	                           ? std::to_string(std::min<std::uint64_t>(move[2].get<std::uint64_t>(), 64u))
	                           : std::string("-");
	return {{"author", "user"}, {"message", "Move"}, {"move", {{"#" + id, "#" + parent + "/children/" + at}}}};
}

/// The number in a step's key, clamped to a range.
/// @param step The step.
/// @param key The key.
/// @param most The largest value.
/// @return The number, 0 when there is none.
double numberOf(const affresco::json& step, const char* key, double most) {
	if(!step.contains(key) || !step[key].is_number()) return 0.0;
	return std::clamp(step[key].get<double>(), -most, most);
}

/// A part's address from an id or an address the step gave: an address ("#id", a JSON Pointer) as it is.
/// @param id The id or address.
/// @return The address; empty for none.
std::string addressOf(const std::string& id) {
	if(id.empty() || id.starts_with('#') || id.starts_with('/')) return id;
	return "#" + id;
}

/// A Sculpt gesture from a step: its kind, its parts, and a move's place and parent or a box.
/// @param twins The screens, whose ids the step's indices name.
/// @param step The step, its "sculpt" an array.
/// @return The gesture.
affresco::Gesture gestureOf(const Twins& twins, const affresco::json& step) {
	const affresco::json& sculpt = step["sculpt"];
	affresco::Gesture gesture;
	gesture.kind = static_cast<affresco::GestureKind>(
	    std::min<std::uint64_t>(sculpt[0].is_number_unsigned() ? sculpt[0].get<std::uint64_t>() : 0u, 6u));
	if(gesture.kind == affresco::GestureKind::Style) gesture.kind = affresco::GestureKind::Remove; // Style's target
	for(std::size_t i = 1; i < std::min<std::size_t>(sculpt.size(), 5u); ++i) {
		const std::string part = addressOf(idOf(twins, sculpt[i]));
		if(!part.empty()) gesture.addresses.push_back(part);
	}
	gesture.toIndex = static_cast<std::size_t>(std::max(0.0, numberOf(step, "to", 64.0)));
	if(step.contains("into")) gesture.into = addressOf(idOf(twins, step["into"]));
	const affresco::json box = step.value("box", affresco::json::array());
	const auto side = [&](std::size_t i) {
		return box.is_array() && i < box.size() && box[i].is_number()
		           ? std::clamp(box[i].get<double>(), -4096.0, 4096.0)
				   : 0.0;
	};
	gesture.box = {.left = side(0u),
	               .top = side(1u),
	               .width = side(2u),
	               .height = side(3u),
	               .parentWidth = 480.0,
	               .parentHeight = 360.0,
	               .changesWidth = side(2u) != 0.0,
	               .changesHeight = side(3u) != 0.0};
	return gesture;
}

/// Runs the person's Sculpt gesture on both screens: they answer alike; one that doesn't land changes nothing, and
/// one that lands is one revision by the person, which undo takes back to the document as it was.
/// @param twins The screens.
/// @param step The step, its "sculpt" an array.
void sculpt(const Twins& twins, const affresco::json& step) {
	if(!step["sculpt"].is_array() || step["sculpt"].empty()) return;
	const affresco::Gesture gesture = gestureOf(twins, step);
	const std::string before = twins.cut.screen->versions().sourceDocument().dump();
	const int revision = twins.cut.screen->revision();
	const affresco::SculptResult one = twins.cut.screen->sculpt(gesture);
	const affresco::SculptResult other = twins.twin.screen->sculpt(gesture);
	if(one.outcome != other.outcome || one.reason != other.reason || one.request != other.request)
		affresco::fuzz::broken("a portal changes no gesture's answer");
	const std::string after = twins.cut.screen->versions().sourceDocument().dump();
	if(one.outcome != affresco::SculptOutcome::Landed) {
		if(after != before || twins.cut.screen->revision() != revision)
			affresco::fuzz::broken("a gesture that doesn't land changes nothing");
		return;
	}
	if(one.revision != revision + 1 || twins.cut.screen->versions().head().author != "user")
		affresco::fuzz::broken("a gesture that lands is one revision by the person");
	if(!step.contains("then")) return;
	if(twins.cut.screen->undo() != twins.twin.screen->undo()) affresco::fuzz::broken("both screens undo alike");
	if(twins.cut.screen->versions().sourceDocument().dump() != before)
		affresco::fuzz::broken("undoing a gesture gives the document back");
}

/// Runs an undo or a restore on both screens.
/// @param twins The screens.
/// @param step The step.
/// @return Whether the step was one of these.
bool goBack(const Twins& twins, const affresco::json& step) {
	if(step.contains("undo")) {
		if(twins.cut.screen->undo() != twins.twin.screen->undo())
			affresco::fuzz::broken("a portal changes no undo's answer");
		return true;
	}
	if(!step.contains("restore") || !step["restore"].is_number_integer()) return false;
	const int revision = static_cast<int>(std::clamp<std::int64_t>(step["restore"].get<std::int64_t>(), 0, 64));
	if(twins.cut.screen->restore(revision) != twins.twin.screen->restore(revision))
		affresco::fuzz::broken("a portal changes no restore's answer");
	return true;
}

/// Runs a change on both screens: an action, a revision, a move, wrap or delete, a Sculpt gesture, an undo or a
/// restore.
/// @param twins The screens.
/// @param step The step.
/// @return Whether the step was one of these.
bool change(const Twins& twins, const affresco::json& step) {
	if(step.contains("action") && step["action"].is_string()) {
		const std::string name = step["action"].get<std::string>();
		const std::string event = step.contains("event") && step["event"].is_object() ? step["event"].dump() : "{}";
		twins.cut.act(name, event);
		twins.twin.act(name, event);
		return true;
	}
	if(step.contains("sculpt")) {
		sculpt(twins, step);
		return true;
	}
	if(!step.contains("revision") && !step.contains("move") && !step.contains("wrap") && !step.contains("delete"))
		return goBack(twins, step);
	const affresco::json revision = step.contains("revision") ? step["revision"] : structural(twins, step);
	if(revision.is_object() && twins.cut.revise(revision.dump()) != twins.twin.revise(revision.dump()))
		affresco::fuzz::broken("a portal changes no revision's answer");
	return true;
}

/// The types, ids and texts of a subtree, one panel a line: what a portal shows of its part, wherever it stands.
/// @param panel The subtree's top.
/// @param depth Its depth, for the indent.
/// @param out The description so far.
void describeContent(const affresco::Panel& panel, int depth, std::string& out) {
	out += std::string(static_cast<std::size_t>(depth), ' ') + typeid(panel).name() + " #" + panel.id();
	if(const auto* label = dynamic_cast<const affresco::Label*>(&panel)) out += " \"" + label->text() + "\"";
	out += '\n';
	for(const auto& child : panel.children()) describeContent(*child, depth + 1, out);
}

/// The first panel of a subtree with an id, depth first.
/// @param panel The subtree's top.
/// @param id The id.
/// @return It, or nullptr.
const affresco::Panel* findId(const affresco::Panel& panel, const std::string& id) {
	if(panel.id() == id) return &panel;
	for(const auto& child : panel.children())
		if(const affresco::Panel* found = findId(*child, id)) return found;
	return nullptr;
}

/// Checks that a plain part's portal shows that part's types, ids and texts, as the app's window does.
/// @param twins The screens.
/// @param portal The portal, on a plain `#id` part.
void checkContent(const Twins& twins, const Live& portal) {
	const std::string id = portal.spec.address.substr(1);
	const affresco::Panel* source = findId(twins.cut.window->root(), id);
	const affresco::Panel* shown = findId(portal.window->root(), id);
	if(source == nullptr || shown == nullptr) return;
	std::string expected;
	std::string drawn;
	describeContent(*source, 0, expected);
	describeContent(*shown, 0, drawn);
	if(expected != drawn) affresco::fuzz::broken("a part's portal shows that part's types, ids and texts");
}

/// Checks a portal against a fresh one of its part: gone, a fresh open is refused; live, it shows the same panels;
/// and with eight open, a ninth is refused.
/// @param twins The screens.
/// @param portal The portal.
/// @param gone Whether the runtime lists it as gone.
void checkAgainstFresh(Twins& twins, const Live& portal, bool gone) {
	const Live fresh = openOn(twins.cut, portal.spec);
	if(!fresh.window) {
		if(!gone) affresco::fuzz::broken("a live portal's part can be cut out again");
		return;
	}
	if(gone) affresco::fuzz::broken("a portal is gone only when its part cannot be found");
	if(!gone && affresco::test::panelsOf(*portal.window) != affresco::test::panelsOf(*fresh.window))
		affresco::fuzz::broken("a live portal shows what a fresh build of its part shows");
	if(twins.live.size() == mostOpen && openOn(twins.cut, portal.spec).window) // eight open: a ninth is refused
		affresco::fuzz::broken("an app has at most 8 portals");
	twins.cut.screen->closePortal(fresh.id);
}

/// Checks one open portal: the runtime lists it with its part, it passes checkAgainstFresh(), and a plain part's shows
/// that part's content.
/// @param twins The screens.
/// @param portal The portal.
/// @param info What the runtime lists of it.
void checkPortal(Twins& twins, const Live& portal, const affresco::format::PortalInfo& info) {
	if(info.id != portal.id || info.spec.address != portal.spec.address || info.spec.item != portal.spec.item)
		affresco::fuzz::broken("portals() lists each portal with its part, in the order they were opened");
	checkAgainstFresh(twins, portal, info.gone);
	if(!info.gone && portal.spec.item.is_null() && portal.spec.address.starts_with('#')) checkContent(twins, portal);
}

/// Checks the portals: the runtime lists the ones held open, in order, and each one passes checkPortal().
/// @param twins The screens.
void checkPortals(Twins& twins) {
	const std::vector<affresco::format::PortalInfo> listed = twins.cut.screen->portals();
	if(listed.size() != twins.live.size()) affresco::fuzz::broken("portals() lists the portals open");
	if(listed.size() > 8u) affresco::fuzz::broken("an app has at most 8 portals");
	for(std::size_t i = 0; i < listed.size() && i < twins.live.size(); ++i)
		checkPortal(twins, twins.live[i], listed[i]);
	if(twins.cut.screen->portals().size() != twins.live.size())
		affresco::fuzz::broken("a closed portal is gone from portals()");
}

/// Runs one step of the script, then checks the documents, the main windows and the portals.
/// @param twins The screens.
/// @param step The step.
void runStep(Twins& twins, const affresco::json& step) {
	if(!step.is_object()) return;
	if(step.contains("wait") && step["wait"].is_number()) wait(twins, step["wait"].get<double>());
	else if(step.contains("open")) open(twins, step["open"]);
	else if(step.contains("close")) close(twins, step["close"]);
	else if(change(twins, step)) wait(twins, 0.0);
	if(twins.cut.screen->documentJson() != twins.twin.screen->documentJson())
		affresco::fuzz::broken("a portal never changes the document");
	if(affresco::test::panelsOf(*twins.cut.window) != affresco::test::panelsOf(*twins.twin.window))
		affresco::fuzz::broken("a portal never changes the app's own window");
	checkPortals(twins);
}

/// Closes every portal, then runs the same change on both screens: it costs both the same, so no portal's reader is
/// left behind.
/// @param twins The screens.
void checkNothingLeft(Twins& twins) {
	while(!twins.live.empty()) close(twins, 0u);
	if(!twins.cut.screen->portals().empty()) affresco::fuzz::broken("closing every portal leaves none");
	const std::string state = twins.cut.screen->stateJson();
	if(state != twins.twin.screen->stateJson()) affresco::fuzz::broken("a portal never changes the state");
	// A change of every state key at once: a reader of any of them runs again
	const affresco::json keys = affresco::json::parse(state);
	affresco::json revision = {{"author", "user"}, {"message", "Probe"}, {"set", affresco::json::object()}};
	for(const auto& [key, value] : keys.items())
		if(value.is_number()) revision["set"]["/state/" + key] = value.get<double>() + 1.0;
	if(revision["set"].empty()) return;
	const bool applied = twins.cut.revise(revision.dump());
	if(twins.twin.revise(revision.dump()) != applied) affresco::fuzz::broken("both screens answer a probe alike");
	wait(twins, 0.0);
	if(!applied) return;
	const affresco::format::UpdateStatistics& one = twins.cut.screen->lastUpdate();
	const affresco::format::UpdateStatistics& other = twins.twin.screen->lastUpdate();
	if(one.panelsApplied != other.panelsApplied || one.panelsVisited != other.panelsVisited ||
	   one.nodesEvaluated != other.nodesEvaluated || one.full != other.full)
		affresco::fuzz::broken("once every portal is closed, a change costs what it costs the twin");
}

} // namespace

/// libFuzzer's entry point: runs the input's script on the screen with portals and its twin, then closes every
/// portal and compares what a change costs each.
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
	if(!twins.cut.load(document.dump()) || !twins.twin.load(document.dump())) return 0;
	std::set<std::string> ids;
	collectIds(document.value("root", affresco::json()), ids);
	twins.ids.assign(ids.begin(), ids.end());
	collectIdentities(document.value("state", affresco::json()), twins.identities);
	std::size_t ran = 0;
	for(const affresco::json& step : steps) {
		if(++ran > 64u) break;
		runStep(twins, step);
	}
	checkNothingLeft(twins);
	return 0;
}
