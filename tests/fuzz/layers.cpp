/// @file
/// Fuzzes layers: a script of commits by three authors (the person, the person's gestures, an agent), proposals
/// opened, accepted and rejected, undos, and views of the layers (hidden layers, shown proposals, fades), over a small
/// app or the input's own screen, run on two headless windows: one the script views through its layers, and a twin
/// never viewed. A view is the person's only. So, after each step:
/// - nothing crashes, and every update gives what a full pass gives (AFFRESCOUI_VERIFY_UPDATES=1);
/// - the two histories are the same (document, state, revision, open proposals): no view, fade or end of a fade made
///   a commit, opened or closed a proposal or changed the state, and the viewed screen's history didn't move at all;
/// - with the empty view, the viewed window shows what the twin's shows: main's head;
/// - hiding a layer then showing it again shows what was shown before;
/// - the layers list the base first, never hideable, then each layer once, a proposal's only while it is open; a view
///   taken keeps only keys that name a layer and proposals that are open (what a forged `layers.json` gives is left
///   out); and the document a view composes loads, the empty view's being main's.
///
/// The input is a JSON object: "steps", a list of at most 64 steps, and optionally "screen", a screen document in
/// place of the built-in one. A step is an object with one of these keys, a node "which" being an index into the
/// document's ids or an id:
/// - "person": [which, text]: the person sets the node's text (author "user"), on both;
/// - "agent": [which, text]: an agent submits the same, applied or proposed by the permissions, on both;
/// - "propose": [which, text]: an agent proposes it, on both;
/// - "gesture": [which, to], "tuck": which, "untuck": which: the person's gestures (Screen::sculpt()), on both, only
///   while the view is main's head (the host pauses them otherwise);
/// - "accept": index, "reject": index: an open proposal, by its place, decided by the person, on both;
/// - "undo": n: the revision n before the head undone, keeping later ones, on both;
/// - "view": {"hidden": [...], "shown": [...]}: a view as a layers file writes it, each hidden key an index into the
///   layers or a key as written, each shown proposal an index into the open proposals or an id as written;
/// - "hide": index, "show": index: the layer at that place hidden or shown, in the view shown;
/// - "fade": [index, progress]: the layer at that place faded; "release": any value ends the fade;
/// - "wait": milliseconds, 0 to 300: both clocks advance and both windows draw a frame per 16 ms.

#include "Fuzz.hpp"

#include "Headless.hpp"
#include "MorphTwins.hpp" // tests/unit

#include <affresco/affresco.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <set>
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

/// The app scripts run on when they bring none: a board the agent may change on its own, parts it can only propose
/// to, and the person as reviewer.
constexpr const char* builtInScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"window": { "width": 480, "height": 360 },
	"permissions": { "allow": [ "user", "agent(#board)" ], "reviewers": [ "user" ] },
	"state": { "count": 2 },
	"root": { "id": "root", "children": [ { "id": "page", "type": "column", "fill": true, "padding": 8, "gap": 6, "children": [
		{ "id": "title", "type": "label", "height": 24, "text": "Title" },
		{ "id": "note", "type": "label", "height": 20, "text": "Note {{state.count}}" },
		{ "id": "board", "type": "row", "height": 24, "gap": 4, "children": [
			{ "id": "a", "type": "label", "width": 60, "text": "A" },
			{ "id": "b", "type": "label", "width": 60, "text": "B" },
			{ "id": "c", "type": "label", "width": 60, "text": "C" }
		] },
		{ "id": "side", "type": "column", "height": 60, "gap": 2, "children": [
			{ "id": "d", "type": "label", "height": 20, "text": "D" },
			{ "id": "e", "type": "label", "height": 20, "text": "E" }
		] },
		{ "id": "statusBar", "type": "label", "height": 20, "text": "Ready" }
	] } ] }
})json";

/// The person, as version control knows them: the author of their edits, gestures and undos.
constexpr const char* person = "user";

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
				if(message.contains("update check"))
					affresco::fuzz::broken("a partial update gives what a full one gives");
			});
			screen->build(*window);
			window->render();
		} catch(const affresco::DocumentError&) {
			return false; // refused, with a message that names the place
		}
		return true;
	}
};

/// The two screens, and what the script picks nodes from.
struct Twins {
	Side cut;                       ///< Viewed through its layers.
	Side twin;                      ///< Never viewed.
	std::vector<std::string> ids{}; ///< The document's node ids, for steps by index.
};

/// What a history is, as the two screens compare it: the document, the state, main's revision and the open
/// proposals with their authors and sizes. Commit ids are left out: a commit's time is the wall clock's second.
/// @param screen The screen.
/// @return It, as text.
std::string historyOf(const affresco::Screen& screen) {
	std::string out = screen.documentJson() + '\n' + screen.stateJson() + '\n' + std::to_string(screen.revision());
	for(const affresco::ProposalInfo& proposal : screen.proposals())
		out += '\n' + std::to_string(proposal.id) + ' ' + proposal.author + ' ' + std::to_string(proposal.commits);
	return out;
}

/// The viewed screen's history as it is exactly, commit ids too: what a view must never move.
/// @param screen The screen.
/// @return It, as text.
std::string exactHistoryOf(affresco::Screen& screen) {
	std::string out = historyOf(screen) + '\n' + screen.versions().head().id;
	for(const affresco::ProposalInfo& proposal : screen.proposals()) out += '\n' + proposal.head;
	return out;
}

/// Collects the node ids of a document's tree.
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

/// Runs frames on both windows, both clocks in step, until neither has a morph running, for at most the morph's limit.
/// @param twins The screens.
void settle(Twins& twins) {
	twins.cut.window->render();
	twins.twin.window->render();
	for(int run = 0; run < affresco::test::morphLimitFrames &&
	                 (twins.cut.window->morph().running() || twins.twin.window->morph().running());
	    ++run) {
		twins.cut.clock.advance(affresco::test::frameMs);
		twins.twin.clock.advance(affresco::test::frameMs);
		twins.cut.window->render();
		twins.twin.window->render();
	}
}

/// Advances both clocks, drawing a frame on both windows per 16 ms.
/// @param twins The screens.
/// @param ms Milliseconds, 0 to 300.
void wait(Twins& twins, double ms) {
	ms = ms > 0.0 ? std::min(ms, 300.0) : 0.0; // NaN too: no time
	do {
		const double step = ms < affresco::test::frameMs ? ms : affresco::test::frameMs;
		twins.cut.clock.advance(step);
		twins.twin.clock.advance(step);
		twins.cut.window->render();
		twins.twin.window->render();
		ms -= step;
	} while(ms > 0.0);
}

/// The text revision a "person", "agent" or "propose" step makes.
/// @param twins The screens.
/// @param step The step's [which, text].
/// @param author Its author.
/// @return The revision; null when the step names no node.
affresco::json textRevision(const Twins& twins, const affresco::json& step, const char* author) {
	if(!step.is_array() || step.empty()) return nullptr;
	const std::string id = idOf(twins, step[0]);
	if(id.empty()) return nullptr;
	const affresco::json text = step.size() > 1u && step[1].is_string() ? step[1] : affresco::json("Changed");
	return {{"author", author}, {"message", "Text of #" + id}, {"set", {{"#" + id + "/text", text}}}};
}

/// Runs a change on one screen; a refusal is the document's answer.
/// @param screen The screen.
/// @param kind "person", "agent" or "propose".
/// @param revision The revision.
/// @return What came of it: "applied", "proposed" or "refused".
std::string_view changeOne(affresco::Screen& screen, const std::string& kind, const affresco::json& revision) {
	try {
		if(kind == "person") return screen.applyRevision(revision.dump()) ? "applied" : "refused";
		const affresco::RevisionResult result =
		    kind == "agent" ? screen.versions().submit(revision) : screen.versions().propose(revision);
		if(result.status == affresco::RevisionStatus::Applied) return "applied";
		return result.status == affresco::RevisionStatus::Proposed ? "proposed" : "refused";
	} catch(const affresco::DocumentError&) {
		return "refused"; // refused, with a message naming the place
	}
}

/// Runs a "person", "agent" or "propose" step on both screens: they answer alike.
/// @param twins The screens.
/// @param kind The step's key.
/// @param step Its value.
void change(Twins& twins, const std::string& kind, const affresco::json& step) {
	const affresco::json revision = textRevision(twins, step, kind == "person" ? person : "agent");
	if(revision.is_null()) return;
	if(changeOne(*twins.cut.screen, kind, revision) != changeOne(*twins.twin.screen, kind, revision))
		affresco::fuzz::broken("both screens answer a change alike");
}

/// Runs a gesture on both screens, while the view is main's head: they answer alike.
/// @param twins The screens.
/// @param kind The gesture.
/// @param step Its value: which, or [which, to] for a move.
void gesture(Twins& twins, affresco::GestureKind kind, const affresco::json& step) {
	if(!twins.cut.screen->layerView().empty()) return; // the host pauses Sculpt while a view is shown
	const affresco::json& which = step.is_array() && !step.empty() ? step[0] : step;
	const std::string id = idOf(twins, which);
	if(id.empty()) return;
	affresco::Gesture made;
	made.kind = kind;
	made.addresses = {"#" + id};
	if(step.is_array() && step.size() > 1u && step[1].is_number_unsigned())
		made.toIndex = static_cast<std::size_t>(std::min<std::uint64_t>(step[1].get<std::uint64_t>(), 16u));
	const affresco::SculptResult one = twins.cut.screen->sculpt(made);
	const affresco::SculptResult other = twins.twin.screen->sculpt(made);
	if(one.outcome != other.outcome || one.revision != other.revision || one.proposal != other.proposal)
		affresco::fuzz::broken("both screens answer a gesture alike");
}

/// Decides an open proposal, by its place, on both screens: they answer alike.
/// @param twins The screens.
/// @param step Its value: the place.
/// @param accepting true to accept it, false to reject it.
void decide(Twins& twins, const affresco::json& step, bool accepting) {
	if(!step.is_number_unsigned()) return;
	const auto one = [&step, accepting](affresco::Screen& screen) {
		const std::vector<affresco::ProposalInfo> open = screen.proposals();
		if(open.empty()) return false;
		const affresco::ProposalInfo& proposal = open[step.get<std::uint64_t>() % open.size()];
		return accepting ? screen.acceptProposal(proposal.id, proposal.head)
		                 : screen.rejectProposal(proposal.id, "Not this one");
	};
	if(one(*twins.cut.screen) != one(*twins.twin.screen)) affresco::fuzz::broken("both screens decide alike");
}

/// Undoes a revision, n before the head, keeping the later ones, on both screens: they answer alike.
/// @param twins The screens.
/// @param step Its value: n.
void undo(Twins& twins, const affresco::json& step) {
	const int head = twins.cut.screen->revision();
	if(head <= 0 || !step.is_number_unsigned()) return;
	const int target = head - static_cast<int>(step.get<std::uint64_t>() % static_cast<std::uint64_t>(head));
	if(twins.cut.screen->revert(target, nullptr) != twins.twin.screen->revert(target, nullptr))
		affresco::fuzz::broken("both screens undo alike");
}

/// The layer at a place among the viewed screen's layers.
/// @param twins The screens.
/// @param which The place.
/// @return Its key; empty when there are none or the place is no number.
std::string layerAt(const Twins& twins, const affresco::json& which) {
	const std::vector<affresco::LayerInfo> layers = twins.cut.screen->layers();
	if(layers.empty() || !which.is_number_unsigned()) return {};
	return layers[which.get<std::uint64_t>() % layers.size()].key;
}

/// The view a "view" step writes, as a layers file would: forged keys and ids are kept as written.
/// @param twins The screens.
/// @param step Its value: {"hidden": [...], "shown": [...]}.
/// @return The view.
affresco::LayerView viewOf(const Twins& twins, const affresco::json& step) {
	affresco::LayerView view;
	if(!step.is_object()) return view;
	const affresco::json hidden = step.value("hidden", affresco::json::array());
	const affresco::json shown = step.value("shown", affresco::json::array());
	const std::vector<affresco::ProposalInfo> open = twins.cut.screen->proposals();
	std::size_t kept = 0;
	for(const affresco::json& key : hidden.is_array() ? hidden : affresco::json::array()) {
		if(++kept > 64u) break; // a layers file keeps at most 64 keys
		if(key.is_string()) view.hidden.push_back(key.get<std::string>());
		else if(const std::string found = layerAt(twins, key); !found.empty()) view.hidden.push_back(found);
	}
	for(const affresco::json& id : shown.is_array() ? shown : affresco::json::array()) {
		if(++kept > 64u) break;
		if(id.is_number_unsigned() && !open.empty())
			view.shown.push_back(open[id.get<std::uint64_t>() % open.size()].id);
		else if(id.is_number_integer()) view.shown.push_back(id.get<int>());
	}
	return view;
}

/// Shows a view on the viewed screen, then checks what it took: only keys that name a layer, only open proposals.
/// @param twins The screens.
/// @param view The view.
/// @return Whether it was taken.
bool show(Twins& twins, affresco::LayerView view) {
	if(twins.cut.screen->setLayerView(std::move(view))) return false;
	std::set<std::string> keys;
	for(const affresco::LayerInfo& layer : twins.cut.screen->layers()) keys.insert(layer.key);
	std::set<int> open;
	for(const affresco::ProposalInfo& proposal : twins.cut.screen->proposals()) open.insert(proposal.id);
	const affresco::LayerView& taken = twins.cut.screen->layerView();
	for(const std::string& key : taken.hidden)
		if(!keys.contains(key)) affresco::fuzz::broken("a view keeps only keys that name a layer");
	for(const int id : taken.shown)
		if(!open.contains(id)) affresco::fuzz::broken("a view shows only open proposals");
	return true;
}

/// Hides a layer, by its place, in the view shown. Hiding it then showing it again shows what was shown before.
/// @param twins The screens.
/// @param step Its value: the place.
void hide(Twins& twins, const affresco::json& step) {
	const std::string key = layerAt(twins, step);
	const affresco::LayerView before = twins.cut.screen->layerView();
	if(key.empty() || before.fade || std::ranges::find(before.hidden, key) != before.hidden.end()) return;
	settle(twins);
	const std::string shown = affresco::test::panelsOf(*twins.cut.window);
	affresco::LayerView hiding = before;
	hiding.hidden.push_back(key);
	if(!show(twins, hiding)) return;
	settle(twins);
	if(!show(twins, before)) affresco::fuzz::broken("the view before a layer was hidden is taken again");
	settle(twins);
	if(affresco::test::panelsOf(*twins.cut.window) != shown)
		affresco::fuzz::broken("hiding a layer then showing it again shows what was shown before");
	static_cast<void>(show(twins, hiding));
}

/// Shows a hidden layer again, by its place.
/// @param twins The screens.
/// @param step Its value: the place.
void unhide(Twins& twins, const affresco::json& step) {
	const std::string key = layerAt(twins, step);
	affresco::LayerView view = twins.cut.screen->layerView();
	if(key.empty() || view.fade) return;
	std::erase(view.hidden, key);
	static_cast<void>(show(twins, view));
}

/// Fades a layer, by its place.
/// @param twins The screens.
/// @param step Its value: [place, progress].
void fade(Twins& twins, const affresco::json& step) {
	if(!step.is_array() || step.size() < 2u || !step[1].is_number()) return;
	const std::string key = layerAt(twins, step[0]);
	if(key.empty()) return;
	const bool faded = twins.cut.screen->fadeLayer(key, step[1].get<float>());
	if(faded && !twins.cut.screen->layerView().fade) affresco::fuzz::broken("a layer being faded is in the view");
}

/// Checks the layers the viewed screen lists: the base first and never hideable, each key once, and a proposal's
/// layer only for an open proposal.
/// @param screen The screen.
void checkLayers(const affresco::Screen& screen) {
	const std::vector<affresco::LayerInfo> layers = screen.layers();
	if(layers.empty()) return;
	if(layers.front().key != affresco::baseLayerKey || layers.front().kind != affresco::LayerKind::Base ||
	   layers.front().hideable)
		affresco::fuzz::broken("the base comes first, and is never hideable");
	std::set<int> open;
	for(const affresco::ProposalInfo& proposal : screen.proposals()) open.insert(proposal.id);
	std::set<std::string> keys;
	for(const affresco::LayerInfo& layer : layers) {
		if(!keys.insert(layer.key).second) affresco::fuzz::broken("each layer is listed once");
		if(layer.kind == affresco::LayerKind::Proposal && !open.contains(layer.proposal))
			affresco::fuzz::broken("a proposal's layer is listed only while it is open");
		if(layer.kind == affresco::LayerKind::Base && &layer != &layers.front())
			affresco::fuzz::broken("there is one base");
	}
}

/// Checks what views compose: the empty one main's document, and the one shown a document that loads.
/// @param screen The screen.
void checkComposition(affresco::Screen& screen) {
	const affresco::VersionControl& versions = screen.versions();
	const affresco::LayerComposition head = versions.composeLayers({});
	if(!head.error && head.document != versions.document())
		affresco::fuzz::broken("the empty view composes main's document");
	affresco::LayerView view = screen.layerView();
	view.fade.reset();
	if(view.empty()) return;
	const affresco::LayerComposition composed = versions.composeLayers(view);
	if(composed.error) return;
	try {
		static_cast<void>(affresco::Screen::fromString(composed.document.dump()));
	} catch(const affresco::DocumentError&) {
		affresco::fuzz::broken("the document a view composes loads");
	}
}

/// Runs a step that touches only the view: the viewed screen's history must not move.
/// @param twins The screens.
/// @param key The step's key.
/// @param value Its value.
void viewStep(Twins& twins, const std::string& key, const affresco::json& value) {
	const std::string before = exactHistoryOf(*twins.cut.screen);
	if(key == "view") static_cast<void>(show(twins, viewOf(twins, value)));
	else if(key == "hide") hide(twins, value);
	else if(key == "show") unhide(twins, value);
	else if(key == "fade") fade(twins, value);
	else twins.cut.screen->endFade();
	wait(twins, 0.0);
	if(exactHistoryOf(*twins.cut.screen) != before)
		affresco::fuzz::broken("a view never makes a commit, opens or closes a proposal, or changes the state");
}

/// Runs a step that changes the history: a commit, a gesture, a decision on a proposal or an undo.
/// @param twins The screens.
/// @param key The step's kind.
/// @param value Its argument.
/// @return Whether the step was one of these.
bool runHistoryStep(Twins& twins, const std::string& key, const affresco::json& value) {
	if(key == "person" || key == "agent" || key == "propose") change(twins, key, value);
	else if(key == "gesture") gesture(twins, affresco::GestureKind::Move, value);
	else if(key == "tuck") gesture(twins, affresco::GestureKind::Tuck, value);
	else if(key == "untuck") gesture(twins, affresco::GestureKind::Untuck, value);
	else if(key == "accept" || key == "reject") decide(twins, value, key == "accept");
	else if(key == "undo") undo(twins, value);
	else return false;
	return true;
}

/// Runs a step of the view (a view, a hide, a show, a fade or its release) or a wait.
/// @param twins The screens.
/// @param key The step's kind.
/// @param value Its argument.
/// @return Whether the step was one of these.
bool runViewStep(Twins& twins, const std::string& key, const affresco::json& value) {
	if(key == "view" || key == "hide" || key == "show" || key == "fade" || key == "release")
		viewStep(twins, key, value);
	else if(key == "wait" && value.is_number()) wait(twins, value.get<double>());
	else return false;
	return true;
}

/// Checks the histories, the layers and, with the empty view, the windows after a step.
/// @param twins The screens.
void checkStep(Twins& twins) {
	if(historyOf(*twins.cut.screen) != historyOf(*twins.twin.screen))
		affresco::fuzz::broken("a view never changes the history: both screens' are the same");
	checkLayers(*twins.cut.screen);
	checkComposition(*twins.cut.screen);
	if(!twins.cut.screen->layerView().empty()) return;
	settle(twins);
	if(affresco::test::panelsOf(*twins.cut.window) != affresco::test::panelsOf(*twins.twin.window))
		affresco::fuzz::broken("the empty view shows main's head");
}

/// Runs one step of the script, then checks the histories, the layers and, with the empty view, the windows.
/// @param twins The screens.
/// @param step The step.
void runStep(Twins& twins, const affresco::json& step) {
	if(!step.is_object() || step.empty()) return;
	const std::string& key = step.begin().key();
	const affresco::json& value = step.begin().value();
	if(!runHistoryStep(twins, key, value) && !runViewStep(twins, key, value)) return;
	checkStep(twins);
}

} // namespace

/// libFuzzer's entry point: runs the input's script on the viewed screen and its twin, then goes back to the empty
/// view, which shows what the twin shows.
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
	std::size_t ran = 0;
	for(const affresco::json& step : steps) {
		if(++ran > 64u) break;
		runStep(twins, step);
	}
	twins.cut.screen->endFade();
	if(twins.cut.screen->setLayerView({})) affresco::fuzz::broken("the empty view is always taken");
	runStep(twins, affresco::json{{"wait", 0}});
	return 0;
}
