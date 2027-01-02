/// @file
/// What of a change somebody is told (Told.hpp).

#include "Told.hpp"

#include <affresco/change/Impact.hpp>

#include <algorithm>
#include <set>
#include <string>
#include <utility>

namespace affresco::change {

namespace {

/// Whether somebody reads every record of a model, and every field. @param program The program. @param viewer Who.
/// @param model The model's name. @param recorded Whether it is about recorded calls, which hold no private field.
/// @return true if a rule lets them, with no condition. A model the program doesn't have may have left records behind.
bool readsWhole(const server::Program& program, const server::Viewer& viewer, const std::string& model, bool recorded) {
	const auto found = program.models().find(model);
	if(found == program.models().end()) return false;
	if(!recorded && !viewer.agent.empty() && !found->second.privateFields.empty()) return false;
	return std::ranges::any_of(program.letting(viewer.roles, "read", model), [](const server::Rule* rule) {
		return !rule->holds && (!rule->fields || rule->fields->contains("*"));
	});
}

/// Leaves out of a review what the records say. @param review It.
void withoutRecords(json& review) {
	review["impact"]["data"] = {{"says", "what becomes of the records is told to whoever decides"},
	                            {"collections", json::array()}};
	review.erase("fits");
	json asks = json::array();
	for(json& ask : review["asks"])
		if(ask.get<std::string>() != recordsDontFit) asks.push_back(std::move(ask));
	review["asks"] = std::move(asks);
}

} // namespace

json shownTo(const server::Program& running, const server::Viewer& viewer, bool decides, json review) {
	if(decides || !review.contains("impact")) return review;
	std::set<std::string> touched;
	for(const json& change : review["impact"]["model"])
		// a new one has no records: the store says so, or that it found some under its name
		if(change["change"] != change["collection"].get<std::string>() + ": a new collection")
			touched.insert(change["collection"].get<std::string>());
	for(const json& collection : review["impact"]["data"]["collections"])
		if(collection["action"] != "create") touched.insert(collection["collection"].get<std::string>());
	const auto reads = [&](const std::string& model) { return readsWhole(running, viewer, model, false); };
	if(!std::ranges::all_of(touched, reads)) withoutRecords(review);
	const auto readsCalls = [&](const auto& model) { return readsWhole(running, viewer, model.first, true); };
	if(review["evidence"].contains("replay") && !std::ranges::all_of(running.models(), readsCalls))
		review["evidence"]["replay"] = {{"verdict", "unknown"},
		                                {"says", "what recorded calls say of it is told to whoever decides"}};
	return review;
}

json inShort(const json& answer) {
	const std::string type = answer.value("type", "");
	json said = {{"type", type}, {"id", answer.value("id", json())}};
	if(type == "refused") {
		const std::string kind = answer.value("kind", "");
		said["kind"] = kind;
		said["message"] = kind == nameOf(server::RefusalKind::Shape) || kind == nameOf(server::RefusalKind::Rule) ||
		                          kind == nameOf(server::RefusalKind::Failed)
		                      ? json("The change can't be made so.")
		                      : answer.value("message", json());
		return said;
	}
	if(answer.contains("proposal")) said["proposal"] = answer["proposal"];
	said["message"] = type == "proposed" ? "It is sent. Somebody who keeps this app looks at it, and decides."
	                                     : "Nothing was sent: it can be proposed.";
	return said;
}

} // namespace affresco::change
