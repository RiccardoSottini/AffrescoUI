/// @file
/// Which parts of an app's state every device it is open on shows, and which each device keeps for itself: what
/// a document's "persist" and "devices" sections say.

#pragma once

#include "affresco/core/Json.hpp"

#include <optional>
#include <string>
#include <vector>

namespace affresco::format {

/// The state places every device shares: the "persist" paths, less those "devices.own" keeps to each device,
/// and those "devices.shared" adds. Every other place is each device's own, and so is what holds the person's own
/// key bindings ("keyBindings") or is among them, whatever the lists say. Nothing in the list is inside another entry.
/// @param document The document as built (a program's tree), already validated; an entry that isn't a state path
/// is left out.
/// @return JSON Pointers into the state ("state.habits" is "/habits"), sorted.
[[nodiscard]] std::vector<std::string> sharedPlaces(const json& document);

/// What is wrong between "persist", "keyBindings" and "devices": a place "devices.own" keeps to each device inside
/// one that every device shares, which couldn't be both, or a place of the key bindings in "devices.shared".
/// @param document The document as built.
/// @return The problem, with its place first ("devices.own[0]: ..."), or std::nullopt if they agree.
[[nodiscard]] std::optional<std::string> devicePlacesProblem(const json& document);

} // namespace affresco::format
