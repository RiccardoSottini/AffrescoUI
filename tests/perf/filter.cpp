/// @file
/// The "filter" workloads, on the Kanban template filled to 400 cards (as the "lens" workloads): what a `filter` on
/// the board's card lists adds to an ordinary update (one card's title changed), with a text every card's title holds,
/// so both draw the same cards, against the same update with no filter.

#include "Bench.hpp"

#include <affresco/affresco.hpp>

#include <cstddef>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace affresco::bench {

namespace {

/// The cards of the board every workload runs on: "lens/…/400"'s.
constexpr int cards = 400;

/// The text the board is filtered by: every card's title holds it, before and after the change.
constexpr const char* searched = "card";

/// The first node of a tree with an id.
/// @param node Where to look, itself first.
/// @param id The id.
/// @return It, or nullptr.
json* nodeWithId(json& node, const std::string& id) {
	if(!node.is_object()) return nullptr;
	if(node.value("id", "") == id) return &node;
	if(json* children = node.contains("children") ? &node["children"] : nullptr; children && children->is_array())
		for(json& child : *children)
			if(json* found = nodeWithId(child, id)) return found;
	return nullptr;
}

/// How many panels of a tree, itself included, have an id.
/// @param panel The tree.
/// @param id The id.
/// @return How many.
std::size_t countWithId(const Panel& panel, const std::string& id) {
	std::size_t count = panel.id() == id ? 1U : 0U;
	for(const std::unique_ptr<Panel>& child : panel.children()) count += countWithId(*child, id);
	return count;
}

/// The 400-card board's document, every title ending in " card", with an action that retitles one card; filtered,
/// its card lists say `"filter": "{{state.search}}"`, the search holding a text every title holds.
/// @param context The context.
/// @param filtered Whether the lists are filtered.
/// @return The document.
/// @throws std::logic_error If the template has no card list.
json boardDocument(const Context& context, bool filtered) {
	json document = kanbanWithCards(jsonNotation(context.templateFolder("kanban")), cards); // its nodes are written
	for(json& card : document["models"]["issues"]["seed"]) card["title"] = card.value("title", std::string()) + " card";
	document["actions"]["retitle"] =
	    json::parse(R"([{"update": "issues", "id": "{{event.id}}", "fields": {"title": "{{event.title}}"}}])");
	if(filtered) {
		json* list = nodeWithId(document["root"], "cards");
		if(!list) throw std::logic_error("filter: the Kanban template has no card list");
		(*list)["filter"] = "{{state.search}}";
		document["state"]["search"] = searched;
	}
	return document;
}

/// What the update with no filter measured, for the filtered one to compare with.
struct Unfiltered {
	double value = 0.0;        ///< Its value (wall clock per update).
	double instructions = 0.0; ///< The instructions retired per update, or 0 where they can't be read.
};

/// "filter/update/400" and "filter/update/400/off": one card's title changed (a record written, its update run and
/// laid out), with the card lists filtered, and as written. The first reports how much longer it takes than the
/// second, which runs first, as a percentage of it: "overNoFilter" by the clock, and "instructionsOverNoFilter" by
/// the instructions the processor retired, which a busy machine barely moves.
/// @param context The context.
/// @param filtered Whether the card lists are filtered.
/// @param off Where the update without a filter puts its numbers, for the filtered one to compare with.
/// @return The workload.
Workload updateWorkload(Context& context, bool filtered, const std::shared_ptr<Unfiltered>& off) {
	const json document = boardDocument(context, filtered);
	const LoadedScreen loaded = context.load(document, jsonNotation(context.templateFolder("kanban")));
	loaded.window.morph().setEnabled(true);
	loaded.window.render();
	const std::string id = document.at("models").at("issues").at("seed").at(0).at("id").get<std::string>();
	const auto renamed = std::make_shared<bool>(false);
	Workload workload{.name = "filter/update/" + std::to_string(cards) + (filtered ? "" : "/off"), .runs = 15};
	workload.step = [loaded, renamed, id = id] { // a copy that moves without throwing
		*renamed = !*renamed;
		const json event = {{"id", id}, {"title", *renamed ? "Renamed card" : "Card"}};
		loaded.screen.runAction("retitle", loaded.window.root(), event.dump());
		runQueuedUpdates(loaded.window);
		layOut(loaded.window);
	};
	workload.report = [filtered, off, &window = loaded.window](json& result) {
		result["cards"] = countWithId(window.root(), "card"); // the same, filtered or not
		const double value = result.value("value", 0.0);
		const double instructions = result.value("retiredInstructions", 0.0);
		if(!filtered) *off = {.value = value, .instructions = instructions};
		if(filtered && off->value > 0.0) result["overNoFilter"] = (value / off->value - 1.0) * 100.0;
		if(filtered && off->instructions > 0.0)
			result["instructionsOverNoFilter"] = (instructions / off->instructions - 1.0) * 100.0;
	};
	return workload;
}

} // namespace

std::vector<Workload> filterWorkloads(Context& context) {
	std::vector<Workload> workloads;
	const auto off = std::make_shared<Unfiltered>();
	workloads.push_back(updateWorkload(context, false, off)); // first: the filtered one compares with it
	workloads.push_back(updateWorkload(context, true, off));
	return workloads;
}

} // namespace affresco::bench
