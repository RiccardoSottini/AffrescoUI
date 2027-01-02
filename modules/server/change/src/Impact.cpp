/// @file
/// What a change of an app does, layer by layer (affresco/change/Impact.hpp).

#include "affresco/change/Impact.hpp"

#include "AccessLines.hpp"

#include <affresco/contract/Compare.hpp>
#include <affresco/contract/Contract.hpp>
#include <affresco/data/Changes.hpp>
#include <affresco/data/Model.hpp>

#include <algorithm>
#include <set>
#include <string_view>
#include <utility>

namespace affresco::change {

namespace {

using server::Rule;

/// The layer of a client's definition, by the word it starts with. @param text It. @return `view`, `state`, `logic`.
std::string layerOf(std::string_view text) {
	const auto starts = [&](std::string_view word) { return text.contains("(" + std::string(word) + " "); };
	if(starts("defstate")) return "state";
	if(starts("defview") || starts("defcomponent") || starts("defscreen")) return "view";
	return "logic";
}

/// Where a change of the clients is. @param at Its place in them. @return The names on the way to it.
std::vector<std::string> partsOf(const json::json_pointer& at) {
	std::vector<std::string> parts;
	for(json::json_pointer rest = at; !rest.empty(); rest.pop_back()) parts.push_back(rest.back());
	std::ranges::reverse(parts);
	return parts;
}

/// The definition or the value a change of a client is in. @param parts partsOf(). @return Its place in the client.
std::string placeOf(const std::vector<std::string>& parts) {
	std::string place;
	for(std::size_t i = 1; i < std::min<std::size_t>(parts.size(), 4); ++i)
		place.append(i == 1 ? "" : "/").append(parts[i]);
	return place;
}

/// Counts what changes in the clients. @param before The clients before. @param after After. @param layers Gets the
/// counts and, by client, the places.
void compareClients(const json& before, const json& after, json& layers) {
	json places = json::object();
	std::map<std::string, int> counts{{"view", 0}, {"logic", 0}, {"state", 0}};
	for(const json& operation : json::diff(before, after)) {
		const json::json_pointer at(operation.at("path").get<std::string>());
		const std::vector<std::string> parts = partsOf(at);
		if(parts.empty()) continue;
		const std::string place = placeOf(parts);
		if(!places[parts[0]].is_array()) places[parts[0]] = json::array();
		if(std::ranges::find(places[parts[0]], json(place)) != places[parts[0]].end()) continue;
		places[parts[0]].push_back(place);
		if(parts.size() >= 4 && parts[1] == "program") {
			const json& in = after.contains(at) ? after : before;
			const json& text = in.at(parts[0]).at("program").at(parts[2]).at(parts[3]);
			++counts[layerOf(text.is_string() ? text.get_ref<const std::string&>() : "")];
		} else if(parts.size() >= 2 && parts[1] != "strings") // texts are listed, and are no layer of their own
			++counts[parts[1] == "state" ? "state" : "logic"];
	}
	for(const auto& [layer, count] : counts) layers[layer] = count;
	layers["clients"] = std::move(places);
}

/// What a change does to the records there are. @param compare The versions. @param models The models' changes.
/// @param impact Gets the data layer.
void compareRecords(const Compare& compare, const data::ModelDiff& models, Impact& impact) {
	json& layer = impact.layers["data"];
	layer = {{"says", "nothing"}, {"collections", json::array()}};
	if(models.changes.empty()) return;
	if(!compare.records) {
		layer["says"] = "the records weren't looked at";
		return;
	}
	std::string says;
	const auto add = [&says](const std::string& line) { says += (says.empty() ? "" : "; ") + line; };
	const auto recordsOf = [&](const std::string& collection) {
		if(!compare.records->models().contains(collection)) return std::string("no record yet");
		const std::size_t count = compare.records->count({.from = collection});
		return std::to_string(count) + (count == 1 ? " record" : " records");
	};
	std::set<std::string> told;
	for(const data::ModelChange& change : models.changes) {
		if(change.kind == data::ChangeClass::Destructive) impact.loses = true;
		if(told.insert(change.text).second) add(change.text + " (" + recordsOf(change.collection) + ")");
	}
	data::FollowReport report = compare.records->plan(compare.now.storeModels());
	for(data::CollectionReport& collection :
	    report.collections) // each quotes a record: how many is enough to decide on
		collection.failures.clear();
	layer["collections"] = report.toJson();
	if(const std::string text = report.text(); !text.empty()) add(text);
	impact.fits = report.ok();
	if(impact.loses) add("what is taken away is kept aside and comes back with a revert");
	layer["says"] = says;
}

/// Says which new fields a rule keeps from those who read the rest of the record. @param compare The versions.
/// @param models The models' changes. @param asks Gets the sentences.
void hiddenFields(const Compare& compare, const data::ModelDiff& models, std::vector<std::string>& asks) {
	for(const data::ModelChange& change : models.changes) {
		const auto was = compare.old.models().find(change.collection);
		const auto is = compare.now.models().find(change.collection);
		if(change.field.empty() || was == compare.old.models().end() || is == compare.now.models().end()) continue;
		if(was->second.fields.fields.contains(change.field) || !is->second.fields.fields.contains(change.field))
			continue;
		for(const Rule& rule : compare.now.rules()) {
			const bool about =
			    rule.models.empty() || std::ranges::find(rule.models, change.collection) != rule.models.end();
			if(rule.says != Rule::Kind::May || !about || !rule.actions.contains("read")) continue;
			if(!rule.fields || rule.fields->contains(change.field)) continue;
			asks.push_back("The rule " + rule.name + " lets " + withArticle(listed(rule.roles)) +
			               " read only some fields of " + change.collection + ". They won't see '" + change.field +
			               "' until it is added to that rule.");
		}
	}
}

/// The worst that happens to the contract of any role, and to whom. @param compare The versions. @param impact Gets
/// the contract layer.
void compareContracts(const Compare& compare, Impact& impact) {
	const std::vector<contract::Bridge> bridges = contract::bridgesOf(compare.old, compare.now);
	contract::Change worst = contract::Change::Same;
	json roles = json::object();
	int broken = 0;
	for(const auto& [role, definition] : compare.old.roles()) {
		contract::Contract after;
		if(compare.now.roles().contains(role)) after = contract::contractOf(compare.now, role);
		const contract::Contract before = contract::contractOf(compare.old, role);
		const contract::Comparison comparison = contract::compare(before, after, bridges);
		if(comparison.change == contract::Change::Same) continue;
		worst = std::max(worst, comparison.change);
		json differences = json::array();
		for(const contract::Difference& difference : comparison.differences)
			differences.push_back(
			    {{"kind", contract::nameOf(difference.change)}, {"at", difference.at}, {"why", difference.why}});
		const json uses = compare.uses.meaning(before, comparison, compare.time);
		broken += uses["clients"]["break"].get<int>() + uses["callers"]["break"].get<int>();
		roles[role] = {{"kind", contract::nameOf(comparison.change)}, {"differences", differences}, {"uses", uses}};
	}
	json over = json::array();
	for(const contract::Bridge& bridge : bridges) over.push_back({{"at", bridge.at}, {"how", bridge.how}});
	impact.layers["contract"] = {{"kind", contract::nameOf(worst)}, {"roles", roles}, {"bridges", over}};
	impact.breaks = broken > 0;
	if(impact.breaks)
		impact.asks.push_back(std::to_string(broken) +
		                      " of those seen in the last 30 days would be left without an answer.");
	else if(worst == contract::Change::Breaking)
		impact.asks.emplace_back(
		    "It takes something away that a client may ask for. Nobody seen in the last 30 days does; "
		    "one that wasn't seen isn't counted.");
}

/// What the infrastructure would have to provide. @param compare The versions. @return The layer.
json comparedResources(const Compare& compare) {
	json lines = json::array();
	for(const char* kind : {"defresource", "defsecret"}) {
		const std::string what = kind == std::string_view("defresource") ? "resource" : "secret";
		for(const server::Definition* is : compare.now.all(kind)) {
			const server::Definition* was = compare.old.find(kind, is->name);
			if(!was) lines.push_back("a new " + what + ", " + is->name + ": " + is->about);
			else if(was->options != is->options) lines.push_back("the " + what + " " + is->name + " changes");
		}
		for(const server::Definition* was : compare.old.all(kind))
			if(!compare.now.find(kind, was->name))
				lines.push_back("the " + what + " " + was->name + " is no longer used");
	}
	return {{"changed", !lines.empty()}, {"resources", lines}};
}

} // namespace

Impact impactOf(const Compare& compare) {
	Impact impact;
	impact.layers = json::object();
	compareClients(compare.before.value("clients", json::object()), compare.after.value("clients", json::object()),
	               impact.layers);
	const data::ModelDiff models =
	    data::compareModels(data::parseModels(compare.old.storeModels()), data::parseModels(compare.now.storeModels()));
	impact.layers["model"] = models.toJson();
	compareRecords(compare, models, impact);
	impact.layers["server"] = servedLines(compare.old, compare.now);
	impact.access = compareAccess(compare.old, compare.now, compare.seed);
	impact.layers["access"] = {
	    {"widened", impact.access.widened}, {"more", impact.access.more}, {"less", impact.access.less}};
	hiddenFields(compare, models, impact.asks);
	compareContracts(compare, impact);
	impact.layers["infrastructure"] = comparedResources(compare);
	if(impact.access.widened) impact.asks.emplace_back("Someone may read or do more than before: see access.");
	if(impact.loses)
		impact.asks.emplace_back("Values are taken away from records. They are kept aside, not destroyed.");
	if(!impact.fits) impact.asks.emplace_back(recordsDontFit);
	return impact;
}

} // namespace affresco::change
