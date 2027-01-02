/// @file
/// Contributions: commands, keybindings and menus.

#include "Chords.hpp"
#include "Contributions.hpp"
#include "Engine.hpp"
#include "KeyNotation.hpp"
#include "NodeKeys.hpp"

#include <format>
#include <algorithm>
#include <array>
#include <functional>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace affresco::format {
namespace {

/// Adds the bindings of one scope to the `keybindings` list.
/// @param engine The runtime, for the commands' titles.
/// @param list The list.
/// @param keys The scope's "keys".
/// @param scope "screen" or "#id".
/// @param actions The document's "actions".
/// @param notation How the keys are labelled: "window.keyLabels".
void addBindings(Engine& engine, json& list, const json& keys, const std::string& scope, const json& actions,
                 std::string_view notation) {
	if(!keys.is_object()) return;
	for(const auto& [written, handler] : keys.items()) {
		const std::string key = normalizeChord(written);
		const json bindings = isBindingList(handler) ? handler : json::array({handler});
		for(const json& binding : bindings) {
			const json& run = isBinding(binding) ? binding["do"] : binding;
			json entry = {{"key", key},
			              {"keyLabel", keyLabel(key, notation)},
			              {"command", nullptr},
			              {"title", nullptr},
			              {"when", isBinding(binding) ? binding.value("when", json()) : json()},
			              {"scope", scope}};
			if(run.is_string()) {
				const std::string name = run.get<std::string>();
				entry["command"] = name;
				const json action = actions.is_object() ? actions.value(name, json()) : json();
				entry["title"] = isCommand(action)
				                     ? declaredText(engine, action, "title", name, "actions." + name + ".title")
				                     : name;
			}
			list.push_back(std::move(entry));
		}
	}
}

/// The `keybindings` variable: the document's "keys" and those of every node with an id.
/// @param engine The runtime.
/// @return The list, the screen's first, then by scope and key.
json keybindingsOf(Engine& engine) {
	const json& document = engine.versions.document();
	const json actions = document.value("actions", json::object());
	const json window = document.value("window", json::object());
	const std::string notation = window.is_object() && window.contains("keyLabels") && window["keyLabels"].is_string()
	                                 ? window["keyLabels"]
	                                 : "platform";
	json list = json::array();
	addBindings(engine, list, document.value("keys", json()), "screen", actions, notation);
	json nodes = json::array();
	for(const auto& [id, keys] : engine.nodeKeys()) addBindings(engine, nodes, *keys, "#" + id, actions, notation);
	// NOLINTNEXTLINE(modernize-use-ranges): json's iterators don't model the ranges concepts
	std::sort(nodes.begin(), nodes.end(), [](const json& a, const json& b) {
		return std::tie(a["scope"].get_ref<const std::string&>(), a["key"].get_ref<const std::string&>()) <
		       std::tie(b["scope"].get_ref<const std::string&>(), b["key"].get_ref<const std::string&>());
	});
	for(json& entry : nodes) list.push_back(std::move(entry));
	return list;
}

/// The `commands` variable: every command of "actions", with its first key.
/// @param engine The runtime.
/// @return The list, sorted by category, then title.
json commandsOf(Engine& engine) {
	const json& document = engine.versions.document();
	json list = json::array();
	if(!document.contains("actions") || !document["actions"].is_object()) return list;
	const json* bindings = engine.document.variable("keybindings");
	for(const auto& [name, action] : document["actions"].items()) {
		if(!isCommand(action)) continue;
		const std::string at = "actions." + name;
		json command = {{"name", name},
		                {"title", declaredText(engine, action, "title", name, at + ".title")},
		                {"category", declaredText(engine, action, "category", "", at + ".category")},
		                {"icon", action.value("icon", json())},
		                {"description", declaredText(engine, action, "description", "", at + ".description")},
		                {"enabled", commandEnabled(engine, name)},
		                {"key", nullptr},
		                {"keyLabel", nullptr}};
		if(const auto arguments = action.find("arguments"); arguments != action.end())
			command["arguments"] = *arguments;
		if(bindings)
			for(const json& binding : *bindings)
				if(binding["command"] == name) {
					command["key"] = binding["key"];
					command["keyLabel"] = binding["keyLabel"];
					break;
				}
		list.push_back(std::move(command));
	}
	// NOLINTNEXTLINE(modernize-use-ranges): json's iterators don't model the ranges concepts
	std::stable_sort(list.begin(), list.end(), [](const json& a, const json& b) {
		return std::tie(a["category"].get_ref<const std::string&>(), a["title"].get_ref<const std::string&>()) <
		       std::tie(b["category"].get_ref<const std::string&>(), b["title"].get_ref<const std::string&>());
	});
	return list;
}

/// Menus open submenus at most this deep, so a menu that contains itself ends.
constexpr int maxMenuDepth = 8;

/// Tells whether a menu item's "when" holds.
/// @param engine The runtime.
/// @param when The expression.
/// @param where Its place.
/// @return Its truth; false (reported) if it fails.
bool shown(Engine& engine, const json& when, const std::string& where) {
	try {
		return truthy(engine.document.evaluate(when, *noVariables(), json::object(), where));
	} catch(const DocumentError& error) {
		engine.report(error.what());
		return false;
	}
}

/// What the menus resolve from, and how many items they may still resolve to.
struct MenuSources {
	const json& menus;                                     ///< The "menus" section.
	std::unordered_map<std::string, const json*> commands; ///< The `commands` variable's commands, by name.
	MenuBudget budget;                                     ///< Items still allowed.
};

/// Gives a menu item what its command says: its title and icon unless the item has its own, whether it is
/// enabled, and its key.
/// @param entry The resolved item.
/// @param item The item as written.
/// @param commands The commands, by name.
void describeCommand(json& entry, const json& item, const std::unordered_map<std::string, const json*>& commands) {
	const auto run = item.find("run");
	if(run == item.end() || !run->is_string()) return;
	const auto command = commands.find(run->get<std::string>());
	if(command == commands.end()) return;
	const json& c = *command->second;
	if(!item.contains("title")) entry["title"] = c["title"];
	if(!item.contains("icon")) entry["icon"] = c["icon"];
	entry["enabled"] = c["enabled"];
	entry["key"] = c["key"];
	entry["keyLabel"] = c["keyLabel"];
}

/// A menu's item as the `menus` variable shows it, before its submenu is resolved.
/// @param engine The runtime, for its title.
/// @param key The item's name.
/// @param item Its declaration.
/// @param commands The `commands` variable's commands, by name.
/// @return `{ name, title, icon, enabled, key, keyLabel, group, separator, order, run, with, submenu }`.
json menuEntry(Engine& engine, const std::string& key, const json& item,
               const std::unordered_map<std::string, const json*>& commands) {
	json entry = {{"name", key},
	              {"title", declaredText(engine, item, "title", key, "menus item " + key + ".title")},
	              {"icon", item.value("icon", json())},
	              {"enabled", true},
	              {"key", nullptr},
	              {"keyLabel", nullptr},
	              {"group", item.value("group", "")},
	              {"separator", false},
	              {"order", item.value("order", 0.0)}};
	if(item.contains("run")) {
		entry["run"] = item["run"];
		if(item.contains("with")) entry["with"] = item["with"];
	}
	describeCommand(entry, item, commands);
	if(const auto submenu = item.find("submenu"); submenu != item.end() && submenu->is_string())
		entry["submenu"] = *submenu;
	return entry;
}

/// Orders a menu's items by group, order and name, and puts a separator between groups.
/// @param kept The items, each with its "order", which it drops.
/// @return The menu.
json grouped(json kept) {
	// NOLINTNEXTLINE(modernize-use-ranges): json's iterators don't model the ranges concepts
	std::stable_sort(kept.begin(), kept.end(), [](const json& a, const json& b) {
		return std::tuple(a["group"].get_ref<const std::string&>(), a["order"].get<double>(),
		                  a["name"].get_ref<const std::string&>()) <
		       std::tuple(b["group"].get_ref<const std::string&>(), b["order"].get<double>(),
		                  b["name"].get_ref<const std::string&>());
	});
	json items = json::array();
	for(json& entry : kept) {
		if(!items.empty() && items.back()["group"] != entry["group"])
			items.push_back({{"separator", true}, {"group", entry["group"]}});
		entry.erase("order");
		items.push_back(std::move(entry));
	}
	return items;
}

/// One menu of the `menus` variable: its items that pass their "when", by group, order and key, with a
/// separator between groups, and what their commands say.
/// @param engine The runtime.
/// @param sources The "menus" section, the commands, and the items still allowed.
/// @param name The menu.
/// @param depth How deep in submenus.
/// @return The items: `{ name, title, icon, enabled, key, keyLabel, group, separator, submenu, run, with }`.
json menuOf(Engine& engine, MenuSources& sources, const std::string& name, int depth) {
	const json& menus = sources.menus;
	if(depth > maxMenuDepth || !menus.contains(name) || !menus[name].is_object()) return json::array();
	json kept = json::array();
	for(const auto& [key, item] : menus[name].items()) {
		if(!item.is_object()) continue;
		if(item.contains("when") && !shown(engine, item["when"], std::format("menus.{}.{}.when", name, key))) continue;
		if(!takeItem(engine, sources.budget, "menus")) break;
		kept.push_back(menuEntry(engine, key, item, sources.commands));
	}
	// Submenus once this menu's own items are counted, so the budget keeps the items nearest the top
	for(json& entry : kept)
		if(const auto submenu = entry.find("submenu"); submenu != entry.end())
			*submenu = menuOf(engine, sources, submenu->get<std::string>(), depth + 1);
	return grouped(std::move(kept));
}

/// The `menus` variable: each menu of "menus", resolved (menuOf()).
/// @param engine The runtime.
/// @return `{ "<menu>": [items] }`.
json menusOf(Engine& engine) {
	const json& document = engine.versions.document();
	json resolved = json::object();
	if(!document.contains("menus") || !document["menus"].is_object()) return resolved;
	MenuSources sources{document["menus"], {}, {}};
	if(const json* commands = engine.document.variable("commands"))
		for(const json& command : *commands)
			if(const auto name = command.find("name"); name != command.end() && name->is_string())
				sources.commands.try_emplace(name->get<std::string>(), &command); // the first of a name, as before
	for(const auto& [name, menu] : document["menus"].items()) resolved[name] = menuOf(engine, sources, name, 0);
	return resolved;
}

} // namespace

bool takeItem(Engine& engine, MenuBudget& budget, std::string_view where) {
	if(budget.left == 0) {
		if(!std::exchange(budget.full, true))
			engine.report(std::string(where) + ": more than " + std::to_string(maxMenuItems) +
			              " items in all; the rest are left out");
		return false;
	}
	--budget.left;
	return true;
}

std::string_view platformName() noexcept {
#ifdef __APPLE__
	return "mac";
#elif defined(_WIN32) // NOLINT(readability-use-concise-preprocessor-directives): #elifdef is C++23
	return "windows";
#else
	return "linux";
#endif
}

std::string declaredText(Engine& engine, const json& owner, const char* key, const std::string& fallback,
                         const std::string& where) {
	std::string text = owner.value(key, fallback);
	if(!text.contains("{{")) return text;
	try {
		const json shown = engine.document.evaluate(text, *noVariables(), json::object(), where);
		return shown.is_string() ? shown.get<std::string>() : shown.dump();
	} catch(const DocumentError& error) {
		engine.report(error.what());
		return text;
	}
}

bool commandEnabled(Engine& engine, std::string_view name) {
	const json& document = engine.versions.document();
	if(!document.contains("actions") || !document["actions"].is_object()) return true;
	const auto action = document["actions"].find(std::string(name));
	if(action == document["actions"].end() || !isCommand(*action) || !action->contains("enablement")) return true;
	try {
		const std::string where = "actions." + std::string(name) + ".enablement";
		return truthy(engine.document.evaluate((*action)["enablement"], *noVariables(), json::object(), where));
	} catch(const DocumentError& error) {
		engine.report(error.what());
		return false;
	}
}

void addContributionVariables(Engine& engine) {
	engine.document.addVariable("context", [&engine] { return engine.contextValue(); });
	engine.document.addVariable("keybindings", [&engine] { return keybindingsOf(engine); });
	engine.document.addVariable("commands", [&engine] { return commandsOf(engine); });
	engine.document.addVariable("menus", [&engine] { return menusOf(engine); });
}

} // namespace affresco::format
