#pragma once

/// @file
/// devices::ownState(): the state each device of an app keeps for itself, for the person to go on with at another.

#include "Places.hpp"

#include "affresco/core/Json.hpp"

#include <functional>
#include <string>
#include <vector>

namespace affresco::devices {

/// The places of a state that aren't among some, as few as say it all, within ContinueLimits: a place that doesn't
/// fit is left out, and the others go on.
/// @param state The state.
/// @param apart The places left out, with all that is in them.
/// @param keeps Tells whether a value is to be left out too.
/// @return The places and their values.
[[nodiscard]] std::vector<PlaceChange> ownState(const json& state, const std::vector<std::string>& apart,
                                                const std::function<bool(const json& value)>& keeps);

} // namespace affresco::devices
