#pragma once

/// @file
/// Settings: the "settings" section (a type with a "default" per setting), the values kept flat in
/// `state.settings`, and the `settings` and `settingsList` variables that read them.

#include "SettingsSection.hpp"

#include "affresco/core/Json.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace affresco::format {

struct Engine;

/// Adds the `settings` (nested, each value or its default) and `settingsList` variables.
/// @param engine The runtime; outlives the variables.
void addSettingsVariables(Engine& engine);

} // namespace affresco::format
