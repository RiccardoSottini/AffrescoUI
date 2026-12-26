#pragma once

/// @file
/// The state places that decide what a press of the person's does: which command, which decision on the app's
/// versions, what a service writes or runs. The app's home takes none of them from another device
/// (modules/screen/README.md, "One app on several devices").

#include "affresco/core/Json.hpp"

#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::services {
class Services;
} // namespace affresco::services

namespace affresco::format {

/// The state places a text names: `state.a.b` is "/a/b", and `state` otherwise (`state[key]`) is "", all of it.
/// @param text Expressions, JSON or a program's code.
/// @return They, in order, each once.
[[nodiscard]] std::vector<std::string> statePlacesIn(std::string_view text);

/// The state places of the person's own key bindings (the "keyBindings" section): each device has its own.
/// @param document The document as built.
/// @return They; none without the section.
[[nodiscard]] std::vector<std::string> bindingPlaces(const json& document);

/// The state places whose value decides what a step reaches or runs once the person sets it off, as a revision's
/// review asks about them (ServiceRules.hpp, "with state.x changed"). They are those named in:
/// - the arguments of a use of a service or a connection that writes or runs, or that can't be told;
/// - those of a step that decides on versions or runs, calls the host, sends to a channel, signs in, or types in a
///   terminal;
/// - what says which action runs: `run`, `do`, a handler, a command, also of the items an expression makes.
///
/// Followed through computed values, not through state copied elsewhere first, nor through a name a program gives a
/// value; items that lie in the state with their actions are bringsAction()'s.
/// @param document The document as built, with its program if it has one.
/// @param services The host's services; nullptr when there are none: each use then counts.
/// @return They, sorted, none inside another; "" is all the state.
[[nodiscard]] std::vector<std::string> decidingPlaces(const json& document, const services::Services* services);

/// The names a value could run something of the app by: its actions, its commands and a program's definitions.
/// @param document The document as built.
/// @return They.
[[nodiscard]] std::set<std::string, std::less<>> runnableNames(const json& document);

/// Whether a value brings an item that says what runs when it is pressed (`{"title": ..., "run": ...}`): a menu or a
/// palette showing it would run that by the press of the person who reads the title.
/// @param before The value it replaces; nullptr for none. What it has already isn't brought.
/// @param after The value.
/// @param names See runnableNames().
/// @return Whether it does.
[[nodiscard]] bool bringsAction(const json* before, const json& after, const std::set<std::string, std::less<>>& names);

} // namespace affresco::format
