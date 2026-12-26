/// @file
/// DeviceHome::State: what a device may be sent, and what it may write: the document's data rules for "device", the
/// places each device keeps for itself, and those that decide what a press at the home does (Home.hpp).

#include "Home.hpp"

#include "DecidingPlaces.hpp"
#include "Mirror.hpp"

#include <algorithm>
#include <chrono>
#include <ranges>

namespace affresco {

using namespace devices;

namespace {

/// Why an item that says what runs is refused.
constexpr auto bringsActionReason = "it says what runs when it is pressed, which only the computer changes";
constexpr std::size_t visitorsKept = 64; ///< Devices remembered after they left.

/// Whether a place meets any of a list.
/// @param place The place.
/// @param places The list.
/// @return Whether it does.
bool meetsAny(std::string_view place, const std::vector<std::string>& places) {
	return std::ranges::any_of(places, [&](const std::string& other) { return meet(place, other); });
}

/// A value inside objects of one key each.
/// @param section The outer key.
/// @param key The inner one.
/// @param value The value.
/// @return `{section: {key: value}}`.
json within(const char* section, const std::string& key, json value) {
	return {{section, json::object({{key, std::move(value)}})}};
}

} // namespace

double DeviceHome::State::secondsNow() {
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::shared_ptr<DeviceHome::State::Visitor> DeviceHome::State::visitor(const std::string& id) {
	if(const auto known = visitors.find(id); known != visitors.end()) return known->second;
	if(visitors.size() >= visitorsKept)
		std::erase_if(visitors, [](const auto& entry) { return entry.second.use_count() == 1; });
	return visitors.emplace(id, std::make_shared<Visitor>()).first->second;
}

void DeviceHome::State::readRules(const json& document) {
	ruled = document.contains("permissions");
	limited = impl.repository.limitsReads(deviceAuthor);
	bindings = format::bindingPlaces(document);
	deciding = format::decidingPlaces(document, &impl.services);
	runnable = format::runnableNames(document);
}

json DeviceHome::State::readableState(json state) const {
	if(!limited) return state;
	json view = impl.repository.readableOf({{"state", std::move(state)}}, deviceAuthor);
	return view.contains("state") ? std::move(view["state"]) : json::object();
}

bool DeviceHome::State::hides(const std::string& collection) const {
	return limited && member(impl.repository.readableOf(within("data", collection, true), deviceAuthor), "data") !=
	                      json::object({{collection, true}});
}

bool DeviceHome::State::hidesPlace(const std::string& place) const {
	if(!limited) return false;
	json probe = json::object();
	return !put(probe, {place, true}) || !valueAt(readableState(std::move(probe)), place);
}

json DeviceHome::State::firstState() const {
	json state = impl.repository.committedView().value("state", json::object());
	const json& initial = member(impl.repository.document(), "state");
	for(const std::string& place : bindings) { // the person's own on this computer
		const json* value = valueAt(initial, place);
		static_cast<void>(put(state, {place, value ? *value : json::array()}));
	}
	return state;
}

json DeviceHome::State::laterState() const {
	json state = member(impl.repository.document(), "state");
	if(!state.is_object()) state = json::object();
	const std::vector<CommitInfo> commits = impl.repository.log();
	for(const json& operation : impl.repository.stateOperations(commits.front().id, commits.back().id))
		if(const auto added = ownAddition(operation); added && !valueAt(state, added->place))
			static_cast<void>(put(state, *added)); // a key a version added begins as the version says
	for(const std::string& root : shared) {
		const json* value = valueAt(values, root);
		static_cast<void>(put(state, {root, value ? std::optional(*value) : std::nullopt}));
	}
	return state;
}

std::optional<PlaceChange> DeviceHome::State::ownAddition(const json& operation) const {
	static constexpr std::string_view section = "/state";
	const std::string path = textOf(operation, "path");
	if(textOf(operation, "op") != "add" || path.size() <= section.size() || !operation.contains("value"))
		return std::nullopt;
	std::string place = path.substr(section.size());
	if(place.ends_with("/-") || meetsAny(place, shared) || hidesPlace(place)) return std::nullopt;
	return PlaceChange{std::move(place), operation["value"]};
}

/* What a device may write */

std::string DeviceHome::State::conflictOf(const std::string& place) const {
	const auto root = std::ranges::find_if(shared, [&](const std::string& other) { return isWithin(place, other); });
	if(root == shared.end()) return {};
	const std::string conflict = conflictPlace(impl.repository.state(), place);
	return isWithin(conflict, *root) ? conflict : *root;
}

std::vector<std::string> DeviceHome::State::conflictsOf(const std::vector<PlaceChange>& places) const {
	std::set<std::string, std::less<>> conflicts;
	for(const PlaceChange& change : places)
		if(std::string conflict = conflictOf(change.place); !conflict.empty()) conflicts.insert(std::move(conflict));
	return outermost(conflicts);
}

std::optional<std::string> DeviceHome::State::placesRefusal(const std::vector<PlaceChange>& places) const {
	for(const PlaceChange& change : places) {
		if(std::ranges::none_of(shared, [&](const std::string& root) { return isWithin(change.place, root); }))
			return "that part of the app isn't shared between devices";
		if(meetsAny(change.place, deciding))
			return "that part of the app says what it does on the computer it is open on: change it there";
	}
	return std::nullopt;
}

std::optional<std::string> DeviceHome::State::stateRefusal(const json& before, const json& after) const {
	for(const auto& [key, value] : after.items()) {
		const auto was = before.find(key);
		if(format::bringsAction(was == before.end() ? nullptr : &*was, value, runnable)) return bringsActionReason;
	}
	if(!ruled) return std::nullopt;
	return impl.repository.writeDenial(std::string(deviceAuthor), {{"state", before}}, {{"state", after}});
}

std::optional<std::string> DeviceHome::State::recordsRefusal(const json& records) const {
	const data::Store& store = impl.runtime.mirror().records();
	std::set<std::string, std::less<>> collections;
	for(const json& record : records) {
		std::string collection = textOf(record, "collection");
		if(record.contains("fields") && store.models().contains(collection)) {
			const std::optional<data::Record> now = store.get(collection, textOf(record, "id"));
			if(format::bringsAction(now ? &now->fields : nullptr, record["fields"], runnable))
				return bringsActionReason;
		}
		collections.insert(std::move(collection));
	}
	if(!ruled) return std::nullopt;
	for(const std::string& collection : collections)
		if(auto denied = impl.repository.writeDenial(std::string(deviceAuthor), within("data", collection, false),
		                                             within("data", collection, true)))
			return denied;
	return std::nullopt;
}

} // namespace affresco
