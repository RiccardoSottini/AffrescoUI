/// @file
/// The "settings" section (SettingsSection.hpp).

#include "SettingsSection.hpp"
#include "NodeKeys.hpp"
#include "StateTypes.hpp"

#include <format>
#include <string_view>
#include <unordered_map>

namespace affresco::format {

void checkSettings(const json& section, const std::string& name) {
	const json& settings = expect::object(section, name);
	// Each group a key is in ("editor" for "editor.fontSize"), with the first key in it: one pass, not one per setting
	std::unordered_map<std::string_view, std::string_view> firstInGroup;
	for(const auto& [key, unused] : settings.items())
		for(auto dot = key.find('.'); dot != std::string::npos; dot = key.find('.', dot + 1))
			firstInGroup.try_emplace(std::string_view(key).substr(0, dot), key);
	for(const auto& [key, type] : settings.items()) {
		const std::string at = std::format("{}.{}", name, key);
		if(key.empty() || key.front() == '.' || key.back() == '.' || key.contains(".."))
			expect::fail(at, "a setting's key is names joined by dots, e.g. \"editor.fontSize\"");
		checkType(type, at);
		if(!type.contains("default")) expect::fail(at, "a setting needs a \"default\"");
		if(const auto problem = typeMismatch(type["default"], type, at + ".default"))
			expect::fail(problem->place, problem->problem);
		if(const auto inside = firstInGroup.find(key); inside != firstInGroup.end())
			expect::fail(at,
			             "'" + key + "' is a setting and a group of settings ('" + std::string(inside->second) + "')");
	}
}

std::optional<std::string> settingKey(std::string_view path) {
	constexpr std::string_view prefix = "settings.";
	if(!path.starts_with(prefix) || path.size() == prefix.size()) return std::nullopt;
	return std::string(path.substr(prefix.size()));
}

std::optional<json::json_pointer> settingPointer(const json& document, std::string_view path,
                                                 const std::string& where) {
	const auto key = settingKey(path);
	if(!key || !document.contains("settings")) return std::nullopt;
	checkSettingValue(document, *key, nullptr, where);
	return json::json_pointer("/settings") / *key;
}

void checkSettingValue(const json& document, const std::string& key, const json* value, const std::string& where) {
	const json* settings = document.contains("settings") ? &document["settings"] : nullptr;
	if(!settings || !settings->is_object() || !settings->contains(key))
		expect::fail(where, "there is no setting '" + key + "' in \"settings\"");
	if(!value) return; // removed: back to its default
	if(const auto problem = typeMismatch(*value, (*settings)[key], "settings." + key))
		expect::fail(where, problem->text());
}

} // namespace affresco::format
