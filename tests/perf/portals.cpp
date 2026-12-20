/// @file
/// The "portals" workloads: what a portal costs to open, what it adds to an update its part reads, and what finding
/// eight portals' parts again costs after their list is sorted. The music player's transport (Tempo, `#player`) and a
/// Kanban card (Flow, `#card`, a row known by its `ref`) are the parts, each portal in a hidden window of its own
/// sharing the app's OpenGL context, as the host opens them. "Every existing workload within 1% with no portal open"
/// is the other workloads, compared between builds: nothing here.

#include "Bench.hpp"

#include <affresco/affresco.hpp>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace affresco::bench {

namespace {

/// The music player's folder, in JSON.
/// @param context The context.
/// @return It.
std::filesystem::path tempoFolder(const Context& context) { return context.examples() / "tempo" / "json"; }

/// The Kanban board's folder, in JSON.
/// @param context The context.
/// @return It.
std::filesystem::path flowFolder(const Context& context) { return context.examples() / "flow" / "json"; }

/// A portal open on a part, in a hidden window of its own.
struct Portal {
	Window* window = nullptr; ///< Its window, owned by the application.
	format::PortalId id = 0;  ///< The portal; 0 while none is open.
};

/// Opens a portal of a part in a new hidden window of the part's frame, sharing the app's context.
/// @param context The context.
/// @param loaded The app.
/// @param spec The part.
/// @return The portal.
/// @throws std::logic_error If it is refused, so that a workload never measures a portal that did not open.
Portal openPortal(Context& context, const LoadedScreen& loaded, const format::PortalSpec& spec) {
	Portal portal;
	portal.window =
	    &context.application().createWindow("portal", static_cast<int>(spec.frame.x), static_cast<int>(spec.frame.y),
		                                    loaded.window, WindowOptions{.decorated = false, .focusOnShow = false});
	const std::optional<format::PortalId> id = loaded.screen.openPortal(spec, *portal.window);
	if(!id) throw std::logic_error("portals: no portal of " + spec.address + ": " + loaded.screen.portalError());
	portal.id = *id;
	return portal;
}

/// The size of a part, as the host gives a portal's frame.
/// @param loaded The app.
/// @param id The part's id.
/// @return Its width and height in the app's window.
/// @throws std::logic_error If no panel has the id.
Vec2 frameOf(const LoadedScreen& loaded, const std::string& id) {
	layOut(loaded.window);
	const Panel* part = loaded.screen.find(id);
	if(part == nullptr) throw std::logic_error("portals: no #" + id);
	return {std::max(part->resolvedSize().x, 16.0f), std::max(part->resolvedSize().y, 16.0f)};
}

/// Where the node with an id is, under a node.
/// @param node The node.
/// @param id The id.
/// @return Its pointer from @p node.
/// @throws std::logic_error If no node has it.
json::json_pointer findNode(const json& node, const std::string& id) {
	if(node.value("id", json()) == id) return json::json_pointer();
	const json children = node.value("children", json::array());
	for(std::size_t i = 0; i < children.size(); ++i) {
		try {
			return json::json_pointer("/children/" + std::to_string(i)) / findNode(children[i], id);
		} catch(const std::logic_error&) { // NOLINT(bugprone-empty-catch): not under this child
		}
	}
	throw std::logic_error("portals: no node #" + id);
}

/// Gives every node id in a subtree a suffix, so that a copy of it stands beside it (handlers, `on...`, are left as
/// they are).
/// @param node The subtree.
/// @param suffix E.g. "Copy".
void renameIds(json& node, const std::string& suffix) {
	if(node.is_object()) {
		if(node.contains("id") && node["id"].is_string()) node["id"] = node["id"].get<std::string>() + suffix;
		for(auto& [key, child] : node.items())
			if(!key.starts_with("on")) renameIds(child, suffix);
	} else if(node.is_array()) {
		for(json& child : node) renameIds(child, suffix);
	}
}

/// The music player's document as the host reads it, with an action that sets the elapsed time (read by the
/// transport's progress bar and its time); its transport copied once more into the main tree, ids renamed, when
/// @p copy is set: the reader work of the part itself, done in the app's own window.
/// @param context The context.
/// @param copy Whether the transport is there twice.
/// @return The document.
json tempoDocument(const Context& context, bool copy) {
	json document = appDocument(tempoFolder(context));
	document["actions"]["portalsElapsed"] = json::parse(R"([{"set": "state.elapsed", "to": "{{event.elapsed}}"}])");
	if(!copy) return document;
	const json::json_pointer at = findNode(document["root"], "player");
	json part = document["root"][at];
	renameIds(part, "Copy");
	document["root"]["children"].push_back(std::move(part));
	return document;
}

/// The music player, loaded into a new hidden window with Morph off and drawn once.
/// @param context The context.
/// @param copy Whether its transport is there twice (tempoDocument()).
/// @return The screen.
LoadedScreen tempo(Context& context, bool copy) {
	const LoadedScreen loaded = context.load(tempoDocument(context, copy), tempoFolder(context));
	loaded.window.morph().setEnabled(false);
	loaded.window.render();
	return loaded;
}

/// The Kanban board, loaded into a new hidden window with Morph off and drawn once.
/// @param context The context.
/// @return The screen.
LoadedScreen flow(Context& context) {
	const LoadedScreen loaded = context.load(appDocument(flowFolder(context)), flowFolder(context));
	loaded.window.morph().setEnabled(false);
	loaded.window.render();
	return loaded;
}

/// The refs of the board's cards, as its rows know them, in the order its data holds them.
/// @param loaded The board.
/// @return They.
std::vector<std::string> cardRefs(const LoadedScreen& loaded) {
	std::vector<std::string> refs;
	const json data = json::parse(loaded.screen.dataJson());
	for(const auto& [collection, records] : data.items()) {
		if(!records.is_array()) continue;
		for(const json& record : records)
			if(record.is_object() && record.contains("ref") && record["ref"].is_string())
				refs.push_back(record["ref"].get<std::string>());
	}
	return refs;
}

/// "portals/open/<name>": a portal of a part opened in a hidden window made beforehand, its tree built, laid out and
/// drawn once. Between runs, unmeasured, it is closed and its window destroyed.
/// @param context The context.
/// @param name "tempo" or "flow".
/// @param loaded The app.
/// @param spec The part, its frame not yet set.
/// @param id The part's id, for its frame.
/// @return The workload.
Workload openWorkload(Context& context, const std::string& name, const LoadedScreen& loaded, format::PortalSpec spec,
                      const std::string& id) {
	spec.frame = frameOf(loaded, id);
	const auto portal = std::make_shared<Portal>();
	Application* application = &context.application();
	Workload workload{.name = "portals/open/" + name, .unit = "ms", .runs = 15};
	const auto close = [application, loaded, portal] {
		if(portal->id != 0) loaded.screen.closePortal(portal->id);
		if(portal->window != nullptr) application->destroyWindow(*portal->window);
		*portal = {};
	};
	workload.prepare = [application, loaded, portal, spec, close] {
		close();
		portal->window =
		    &application->createWindow("portal", static_cast<int>(spec.frame.x), static_cast<int>(spec.frame.y),
			                           loaded.window, WindowOptions{.decorated = false, .focusOnShow = false});
	};
	workload.step = [loaded, portal, spec] {
		const std::optional<format::PortalId> opened = loaded.screen.openPortal(spec, *portal->window);
		if(!opened)
			throw std::logic_error("portals: no portal of " + spec.address + ": " + loaded.screen.portalError());
		portal->id = *opened;
		layOut(*portal->window);
		portal->window->render();
	};
	workload.report = [portal, close](json& result) {
		if(portal->window != nullptr) result["panels"] = panelCount(portal->window->root());
		close();
	};
	return workload;
}

/// The percentage by which one result's field is over another's.
/// @param result The result.
/// @param base The result compared with.
/// @param field E.g. "value".
/// @return The percentage, or 0 if the base has none.
double percentOver(const json& result, const json& base, const char* field) {
	const double baseValue = base.value(field, 0.0);
	return baseValue > 0.0 ? (result.value(field, 0.0) / baseValue - 1.0) * 100.0 : 0.0;
}

/// What an update workload runs on: the music player, with its transport cut out, copied, or neither.
enum class Transport {
	Alone,  ///< Neither: the app as it is.
	Copied, ///< Copied once more into the app's own tree: the part's reader work, done there.
	CutOut, ///< Cut out into a portal.
};

/// "portals/update/tempo", "/none" and "/copy": the elapsed time set (a state key written, its update run and laid
/// out, in every window; not drawn, since a second window's frame is no reader work), with the transport cut out into
/// a portal, with no portal, and with the transport copied into the app's own tree. "/none" runs first and "/copy"
/// second; the portal's run reports how much it is over each, as a percentage of time ("overNone", "overCopy") and of
/// retired instructions ("...Instructions"): the portal adds at most the part's own reader work, so "/copy" bounds it.
/// @param context The context.
/// @param transport Which.
/// @param bases Where "/none" and "/copy" put their results, for the portal's to compare with.
/// @return The workload.
Workload updateWorkload(Context& context, Transport transport, const std::shared_ptr<json>& bases) {
	const LoadedScreen loaded = tempo(context, transport == Transport::Copied);
	Window* shown = nullptr;
	if(transport == Transport::CutOut)
		shown = openPortal(context, loaded, {"#player", nullptr, frameOf(loaded, "player")}).window;
	const auto elapsed = std::make_shared<int>(0);
	const char* suffix = transport == Transport::Alone ? "/none" : transport == Transport::Copied ? "/copy" : "";
	Workload workload{.name = std::string("portals/update/tempo") + suffix, .runs = 15};
	workload.step = [loaded, elapsed, shown] {
		*elapsed = (*elapsed + 1) % 200;
		loaded.screen.runAction("portalsElapsed", loaded.window.root(), json({{"elapsed", *elapsed}}).dump());
		runQueuedUpdates(loaded.window);
		layOut(loaded.window);
		if(shown != nullptr) layOut(*shown);
	};
	workload.report = [transport, bases](json& result) {
		if(transport != Transport::CutOut) {
			(*bases)[transport == Transport::Alone ? "none" : "copy"] = result;
			return;
		}
		for(const auto& [base, key] : {std::pair{"none", "overNone"}, std::pair{"copy", "overCopy"}}) {
			const json& compared = bases->value(base, json::object());
			result[key] = percentOver(result, compared, "value");
			if(result.contains("retiredInstructions"))
				result[std::string(key) + "Instructions"] = percentOver(result, compared, "retiredInstructions");
		}
	};
	return workload;
}

/// "portals/refind/8" and "/none": the board's order switched between manual and priority (every card's row moves),
/// its update run, laid out and drawn, with eight cards cut out into portals by their refs, and with none. "/none"
/// runs first; the portals' run reports how many milliseconds more it takes ("overNone"): what finding eight parts
/// again, and drawing them, costs.
/// @param context The context.
/// @param portals Whether eight cards are cut out.
/// @param none Where "/none" puts its value, for the other to compare with.
/// @return The workload.
Workload refindWorkload(Context& context, bool portals, const std::shared_ptr<double>& none) {
	const LoadedScreen loaded = flow(context);
	const auto shown = std::make_shared<std::vector<Window*>>();
	if(portals) {
		const std::vector<std::string> refs = cardRefs(loaded);
		if(refs.size() < 8u) throw std::logic_error("portals: the board has fewer than 8 cards");
		const Vec2 frame = frameOf(loaded, "card");
		for(std::size_t i = 0; i < 8u; ++i)
			shown->push_back(openPortal(context, loaded, {"#card", refs[i], frame}).window);
	}
	const auto priority = std::make_shared<bool>(false);
	Workload workload{.name = std::string("portals/refind/8") + (portals ? "" : "/none"), .unit = "ms", .runs = 15};
	workload.step = [loaded, shown, priority] {
		*priority = !*priority;
		std::string error;
		const json revision = {
		    {"author", "user"}, {"message", "Order"}, {"set", {{"/state/order", *priority ? "priority" : "manual"}}}};
		if(!loaded.screen.applyRevision(revision.dump(), &error)) throw std::logic_error("portals: " + error);
		runQueuedUpdates(loaded.window);
		layOut(loaded.window);
		loaded.window.render();
		for(Window* window : *shown) {
			layOut(*window);
			window->render();
		}
	};
	workload.report = [loaded, portals, none](json& result) {
		if(!portals) {
			*none = result.value("value", 0.0);
			return;
		}
		result["overNone"] = result.value("value", 0.0) - *none;
		std::size_t gone = 0;
		for(const format::PortalInfo& info : loaded.screen.portals()) gone += info.gone ? 1u : 0u;
		if(gone != 0u) throw std::logic_error("portals: a card's portal lost its card");
	};
	return workload;
}

} // namespace

/// The portal workloads: opening, updating and finding parts again, each beside its run with none.
/// @param context The bench's context.
/// @return The workloads.
std::vector<Workload> portalWorkloads(Context& context) {
	std::vector<Workload> workloads;
	const LoadedScreen player = tempo(context, false);
	workloads.push_back(openWorkload(context, "tempo", player, {"#player", nullptr, {}}, "player"));
	const LoadedScreen board = flow(context);
	const std::vector<std::string> refs = cardRefs(board);
	if(refs.empty()) throw std::logic_error("portals: the board has no cards");
	workloads.push_back(openWorkload(context, "flow", board, {"#card", refs.front(), {}}, "card"));
	const auto bases = std::make_shared<json>(json::object());
	workloads.push_back(updateWorkload(context, Transport::Alone, bases)); // first: the portal's run compares with them
	workloads.push_back(updateWorkload(context, Transport::Copied, bases));
	workloads.push_back(updateWorkload(context, Transport::CutOut, bases));
	const auto none = std::make_shared<double>(0.0);
	workloads.push_back(refindWorkload(context, false, none));
	workloads.push_back(refindWorkload(context, true, none));
	return workloads;
}

} // namespace affresco::bench
