#pragma once

/// @file
/// Contributions (rfcs/0001-contributions.md): commands, keybindings and the `context` keys they are judged by,
/// offered to expressions as the `commands`, `keybindings` and `context` variables.

#include "CommandWords.hpp"
#include "NodeKeys.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace affresco::format {

struct Engine;

/// Tells whether a command can run from a key, a menu or a palette: its "enablement" is true, or it has none.
/// Steps and actions that aren't commands always can.
/// @param engine The runtime.
/// @param name The action's name.
/// @return true if it is enabled; false if its "enablement" fails (which is reported).
[[nodiscard]] bool commandEnabled(Engine& engine, std::string_view name);

/// Adds the `context`, `commands`, `keybindings` and `menus` variables to an engine's document.
/// @param engine The runtime; outlives the variables.
void addContributionVariables(Engine& engine);

/// A title or description a document declares outside its nodes (a command's, a menu item's, a setting's, the
/// window's): its text, evaluated when it holds an expression, so that `t()` can translate it.
/// @param engine The runtime.
/// @param owner The object that declares it.
/// @param key Its key there.
/// @param fallback What it is if the object has none.
/// @param where Its place, for errors.
/// @return The text; as written if it can't be evaluated, which is reported.
[[nodiscard]] std::string declaredText(Engine& engine, const json& owner, const char* key, const std::string& fallback,
                                       const std::string& where);

/// The menus resolve to at most this many items in all: items that open their own menu again would otherwise
/// multiply at every level.
inline constexpr std::size_t maxMenuItems = 10000;

/// How many more menu items may be made, submenus' included.
struct MenuBudget {
	std::size_t left = maxMenuItems; ///< Items still allowed.
	bool full = false;               ///< Whether an item was left out (reported once).
};

/// Takes one item from a budget.
/// @param engine The runtime, which hears once that the budget ran out.
/// @param budget The budget.
/// @param where What is being made, for the report.
/// @return false if the budget is spent: the item and the rest are left out.
[[nodiscard]] bool takeItem(Engine& engine, MenuBudget& budget, std::string_view where);

/// The platform, as `context.platform` names it.
/// @return "mac", "windows" or "linux".
[[nodiscard]] std::string_view platformName() noexcept;

} // namespace affresco::format
