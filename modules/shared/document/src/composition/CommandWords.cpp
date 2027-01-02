/// @file
/// The words of commands, key bindings and menus (CommandWords.hpp).

#include "CommandWords.hpp"
#include "NodeKeys.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <string>

namespace affresco::format {

namespace {

/// Tells whether a key belongs to commands.
/// @param key The key.
/// @return true for "title", "do", ...
bool commandKey(std::string_view key) { return std::ranges::find(commandKeys, key) != commandKeys.end(); }

} // namespace

void checkMenus(const json& section, const std::string& name) {
	static constexpr std::array keys = {"run", "with", "submenu", "group", "order", "when", "title", "icon"};
	for(const auto& [menu, items] : expect::object(section, name).items())
		for(const auto& [key, item] : expect::object(items, concatenate(name, ".", menu)).items()) {
			const std::string at = std::format("{}.{}.{}", name, menu, key);
			for(const auto& [property, value] : expect::object(item, at).items())
				if(std::ranges::find(keys, property) == keys.end())
					expect::fail(at, "unknown key '" + property +
					                     "' (a menu item has run, with, submenu, group, order, "
					                     "when, title, icon)");
			if(!item.contains("run") && !item.contains("submenu"))
				expect::fail(at, R"(a menu item needs "run" or "submenu")");
			if(item.contains("submenu") && !section.contains(expect::string(item["submenu"], at + ".submenu")))
				expect::fail(at + ".submenu",
				             "there is no menu '" + item["submenu"].get<std::string>() + "' in \"menus\"");
			if(item.contains("order") && !item["order"].is_number()) expect::fail(at + ".order", "expected a number");
			if(item.contains("group")) (void)expect::string(item["group"], at + ".group");
		}
}

bool isCommand(const json& action) {
	if(!action.is_object() || action.empty()) return false;
	bool own = false; // a key only commands have
	for(const auto& [key, value] : action.items()) {
		if(!commandKey(key)) return false;
		own = own || key != "do";
	}
	return own || action.contains("do");
}

void checkCommand(const json& action, const std::string& where) {
	if(!action.is_object()) return;
	const bool command = std::ranges::any_of(
	    action.items(), [](const auto& item) { return commandKey(item.key()) && item.key() != "do"; });
	const bool steps = std::ranges::any_of(action.items(), [](const auto& item) { return !commandKey(item.key()); });
	if(command && steps)
		fail(where, "an action is a command (title, category, icon, enablement, description, do) or steps, not both");
}

bool isBinding(const json& binding) {
	if(!binding.is_object() || !binding.contains("do")) return false;
	return std::ranges::all_of(binding.items(), [](const auto& item) {
		return item.key() == "do" || item.key() == "when" || item.key() == "with";
	});
}

bool isBindingList(const json& handler) {
	return handler.is_array() && !handler.empty() && std::ranges::all_of(handler, isBinding);
}

} // namespace affresco::format
