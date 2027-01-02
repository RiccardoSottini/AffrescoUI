/// @file
/// The "devices" section: which state places every device an app is open on shares, beside the "persist" ones,
/// and which each keeps for itself (Devices.hpp).

#include "SectionRegistry.hpp"
#include "affresco/document/Devices.hpp"

#include "affresco/core/DocumentRules.hpp"

#include <algorithm>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

constexpr std::size_t maxDevicePlaces = 256; ///< Paths in "devices.own" or "devices.shared".

/// A state path as a JSON Pointer into the state.
/// @param path The path, e.g. "state.habits.list".
/// @return The pointer, e.g. "/habits/list"; empty if it isn't a path under state.
std::string pointerOf(std::string_view path) {
	constexpr std::string_view prefix = "state.";
	if(!path.starts_with(prefix) || path.size() == prefix.size()) return {};
	std::string pointer = "/";
	for(const char c : path.substr(prefix.size())) {
		if(c == '.') pointer += '/';
		else if(c == '~') pointer += "~0";
		else if(c == '/') pointer += "~1";
		else pointer += c;
	}
	return pointer;
}

/// Tells whether a place is another or inside it.
/// @param place A JSON Pointer.
/// @param around The other.
/// @return Whether it is.
bool within(std::string_view place, std::string_view around) {
	return place.starts_with(around) && (place.size() == around.size() || place[around.size()] == '/');
}

/// Whether a place is, holds or is inside the person's own key bindings, which each device has for itself.
/// @param place The place.
/// @param bindings Where they are (bindingPlaces()).
/// @return Whether it is.
bool meetsBindings(std::string_view place, const std::vector<std::string>& bindings) {
	return std::ranges::any_of(bindings,
	                           [&](const std::string& other) { return within(place, other) || within(other, place); });
}

/// The state paths a list holds.
/// @param list The list, or null.
/// @return Their pointers, in the list's order; empty where an entry isn't a state path.
std::vector<std::string> pointersOf(const json* list) {
	std::vector<std::string> pointers;
	if(!list || !list->is_array()) return pointers;
	for(const json& path : *list)
		pointers.push_back(path.is_string() ? pointerOf(path.get_ref<const std::string&>()) : std::string());
	return pointers;
}

/// A member of a value.
/// @param value The value, or null.
/// @param key The member.
/// @return It, or null.
const json* memberOf(const json* value, const char* key) {
	if(!value || !value->is_object()) return nullptr;
	const auto found = value->find(key);
	return found == value->end() ? nullptr : &*found;
}

/// Checks a list of state paths.
/// @param value The value.
/// @param at "devices.own" or "devices.shared".
/// @throws DocumentError If it isn't one.
void checkPlaces(const json& value, const std::string& at) {
	if(!value.is_array() || value.size() > maxDevicePlaces)
		expect::fail(
		    at, std::format("expected a list of at most {} state paths, e.g. [\"state.filter\"]", maxDevicePlaces));
	for(std::size_t i = 0; i < value.size(); ++i) {
		const std::string where = std::format("{}[{}]", at, i);
		if(pointerOf(expect::string(value[i], where)).empty())
			expect::fail(where, "expected a path under state, e.g. \"state.filter\"");
	}
}

/// Checks the collections whose records the app numbers.
/// @param value The value.
/// @param at "devices.numbered".
/// @throws DocumentError If it isn't a list of names.
void checkNumbered(const json& value, const std::string& at) {
	if(!value.is_array() || value.size() > maxDevicePlaces)
		expect::fail(at, "expected a list of models, e.g. [\"tickets\"]");
	for(std::size_t i = 0; i < value.size(); ++i) {
		const std::string where = std::format("{}[{}]", at, i);
		if(expect::string(value[i], where).empty()) expect::fail(where, "expected a model's name");
	}
}

/// "devices": the state places every device shares, those each keeps for itself, and the records the app numbers.
/// @param value The value.
/// @param name "devices".
/// @throws DocumentError If it isn't one, or a place is in both lists.
void checkDevices(const json& value, const std::string& name) {
	for(const auto& [key, list] : expect::object(value, name).items()) {
		const std::string at = std::format("{}.{}", name, key);
		if(key == "numbered") {
			checkNumbered(list, at);
			continue;
		}
		if(key != "own" && key != "shared") expect::fail(at, "unknown property (expected own, shared or numbered)");
		checkPlaces(list, at);
	}
	// Judged without "persist" here, and with it once the whole document is read (Rules::validate())
	if(const std::optional<std::string> problem = devicePlacesProblem(json::object({{name, value}}))) {
		const std::size_t colon = problem->find(": ");
		expect::fail(problem->substr(0, colon), problem->substr(colon + 2));
	}
}

} // namespace

std::vector<std::string> bindingPlaces(const json& document) {
	const auto path = document.find("keyBindings");
	if(path == document.end() || !path->is_string()) return {};
	const std::string pointer = pointerOf(path->get_ref<const std::string&>());
	return pointer.empty() ? std::vector<std::string>{} : std::vector{pointer};
}

std::vector<std::string> sharedPlaces(const json& document) {
	const json* devices = memberOf(&document, "devices");
	const std::vector<std::string> own = pointersOf(memberOf(devices, "own"));
	const auto kept = [&](const std::string& place) {
		return std::ranges::any_of(own,
		                           [&](const std::string& around) { return !around.empty() && within(place, around); });
	};
	std::vector<std::string> places = pointersOf(memberOf(devices, "shared"));
	for(std::string& place : pointersOf(memberOf(&document, "persist")))
		if(!kept(place)) places.push_back(std::move(place));
	const std::vector<std::string> bindings = bindingPlaces(document);
	std::erase_if(places, [&](const std::string& place) { return place.empty() || meetsBindings(place, bindings); });
	std::ranges::sort(places);
	// Sorted, a place comes right after one around it, or after another place inside that one
	std::vector<std::string> outermost;
	for(std::string& place : places)
		if(std::ranges::none_of(outermost, [&](const std::string& around) { return within(place, around); }))
			outermost.push_back(std::move(place));
	return outermost;
}

bool isNumbered(const json& document, const std::string& collection) {
	const json* numbered = memberOf(memberOf(&document, "devices"), "numbered");
	return numbered && numbered->is_array() && std::ranges::find(*numbered, json(collection)) != numbered->end();
}

std::optional<std::string> devicePlacesProblem(const json& document) {
	const json* devices = memberOf(&document, "devices");
	const std::vector<std::string> own = pointersOf(memberOf(devices, "own"));
	const std::vector<std::string> added = pointersOf(memberOf(devices, "shared"));
	const std::vector<std::string> shared = sharedPlaces(document);
	const std::vector<std::string> bindings = bindingPlaces(document);
	for(std::size_t i = 0; i < added.size(); ++i)
		if(!added[i].empty() && meetsBindings(added[i], bindings))
			return std::format("devices.shared[{}]: the person's own key bindings (\"keyBindings\") are each device's "
			                   "own: share the parts beside them instead",
			                   i);
	for(std::size_t i = 0; i < own.size(); ++i) {
		if(own[i].empty()) continue;
		if(std::ranges::find(added, own[i]) != added.end())
			return std::format("devices.own[{}]: also in \"shared\": a place is each device's own or every device's",
			                   i);
		if(std::ranges::any_of(shared, [&](const std::string& around) { return within(own[i], around); }))
			return std::format("devices.own[{}]: inside a place every device shares (\"persist\" or \"shared\"): list "
			                   "the parts that are shared instead",
			                   i);
	}
	return std::nullopt;
}

SectionType devicesSection() { return {.name = "devices", .validate = checkDevices, .capability = true}; }

} // namespace affresco::format
