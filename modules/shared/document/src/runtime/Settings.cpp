/// @file
/// Settings: the "settings" section, its checked writes, and the `settings` and `settingsList` variables.

#include "Settings.hpp"
#include "Contributions.hpp"
#include "Engine.hpp"
#include "StateTypes.hpp"

#include <algorithm>
#include <format>
#include <string_view>
#include <unordered_map>

namespace affresco::format {

namespace {

/// The value a setting has: the one in `state.settings`, else its default.
/// @param state The state.
/// @param key The setting.
/// @param type Its type.
/// @return The value.
const json& settingValue(const json& state, const std::string& key, const json& type) {
	if(const auto values = state.find("settings"); values != state.end() && values->is_object())
		if(const auto value = values->find(key); value != values->end()) return *value;
	return type["default"];
}

/// The `settings` variable: each setting's value, nested by the dots of its key.
/// @param engine The runtime.
/// @return The object, e.g. `{ "editor": { "fontSize": 14 } }`.
json settingsOf(Engine& engine) {
	if(ReadSet* reads = engine.document.reads()) reads->addPath("/settings"); // read in place, not through a path
	const json& document = engine.versions.document();
	json nested = json::object();
	if(!document.contains("settings") || !document["settings"].is_object()) return nested;
	for(const auto& [key, type] : document["settings"].items()) {
		json* at = &nested;
		std::string_view rest = key;
		for(auto dot = rest.find('.'); dot != std::string_view::npos; dot = rest.find('.')) {
			json& group = (*at)[std::string(rest.substr(0, dot))];
			if(!group.is_object()) group = json::object(); // checkSettings() keeps groups and settings apart
			at = &group;
			rest.remove_prefix(dot + 1);
		}
		(*at)[std::string(rest)] = settingValue(engine.versions.state(), key, type);
	}
	return nested;
}

/// The `settingsList` variable: one entry per setting, for a settings page.
/// @param engine The runtime.
/// @return `{ key, title, description, type, value, default, modified, enum, minimum, maximum }` per setting, by key.
json settingsListOf(Engine& engine) {
	if(ReadSet* reads = engine.document.reads()) reads->addPath("/settings"); // read in place, not through a path
	const json& document = engine.versions.document();
	json list = json::array();
	if(!document.contains("settings") || !document["settings"].is_object()) return list;
	for(const auto& [key, type] : document["settings"].items()) {
		const json& value = settingValue(engine.versions.state(), key, type);
		const json& kind = type.value("type", json());
		list.push_back(
		    {{"key", key},
			 {"title", declaredText(engine, type, "title", key, "settings." + key + ".title")},
			 {"description", declaredText(engine, type, "description", "", "settings." + key + ".description")},
			 {"type", kind.is_array() && !kind.empty() ? kind[0] : kind},
			 {"value", value},
			 {"default", type["default"]},
			 {"modified", value != type["default"]},
			 {"enum", type.value("enum", json())},
			 {"minimum", type.value("minimum", json())},
			 {"maximum", type.value("maximum", json())}});
	}
	// NOLINTNEXTLINE(modernize-use-ranges): a json array isn't a sortable range
	std::sort(list.begin(), list.end(), [](const json& a, const json& b) { return a["key"] < b["key"]; });
	return list;
}

} // namespace

void addSettingsVariables(Engine& engine) {
	engine.document.addVariable("settings", [&engine] { return settingsOf(engine); });
	engine.document.addVariable("settingsList", [&engine] { return settingsListOf(engine); });
}

} // namespace affresco::format
