#pragma once

/// @file
/// The words of commands, key bindings and menus (rfcs/0001-contributions.md): what tells a command from steps and a
/// binding from a handler, and the check of the "menus" section. Contributions.hpp offers them to expressions.

#include "affresco/core/Json.hpp"

#include <array>
#include <string>
#include <string_view>

namespace affresco::format {

/// The keys of a command, an action written as an object that describes itself.
inline constexpr std::array<std::string_view, 7> commandKeys = {"title",       "category", "icon",     "enablement",
                                                                "description", "do",       "arguments"};

/// Tells whether an action is a command: an object with "do" or a key only commands have, and only command
/// keys.
/// @param action The action, as written in "actions".
/// @return true if it is one.
[[nodiscard]] bool isCommand(const json& action);

/// Checks an action written as an object: it is a command or steps, never both.
/// @param action The action.
/// @param where Its place, for errors.
/// @throws DocumentError If it has a command key ("title", "enablement", ...) and a key no command has.
void checkCommand(const json& action, const std::string& where);

/// Tells whether a binding is an object `{when, do, with}`, not inline steps.
/// @param binding The binding.
/// @return true if it has "do" and only those keys.
[[nodiscard]] bool isBinding(const json& binding);

/// Tells whether a key's handler is a list of bindings, tried in order, not a list of steps.
/// @param handler The handler.
/// @return true if it is a non-empty list of binding objects.
[[nodiscard]] bool isBindingList(const json& handler);

/// Checks the "menus" section: `"<menu>": { "<item>": { run, with, submenu, group, order, when, title, icon }
/// }`, a "submenu" naming another menu.
/// @param section The section.
/// @param name "menus".
/// @throws DocumentError If an item is malformed.
void checkMenus(const json& section, const std::string& name);

} // namespace affresco::format
