#pragma once

/// @file
/// devices: the places of a state that two devices share, as JSON Pointers: what changed between two states, the
/// smallest places that say it, and putting a change into a state.

#include "affresco/core/Json.hpp"

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::devices {

/// One place of a state and what it holds now.
struct PlaceChange {
	std::string place;         ///< The place, as a JSON Pointer into the state.
	std::optional<json> value; ///< Its value; std::nullopt when the place is gone.
};

/// The value at a place.
/// @param state The state.
/// @param place The place.
/// @return It, or nullptr if there is none.
[[nodiscard]] const json* valueAt(const json& state, std::string_view place);

/// Whether one place is another, or is inside it.
/// @param place The place.
/// @param around The other.
/// @return Whether it is.
[[nodiscard]] bool isWithin(std::string_view place, std::string_view around) noexcept;

/// Whether two places meet: one is the other or is inside it.
/// @param a One.
/// @param b The other.
/// @return Whether they do.
[[nodiscard]] bool meet(std::string_view a, std::string_view b) noexcept;

/// The smallest places that differ between two values of one place. Objects are compared member by member, and lists
/// of the same length item by item; a list that grew or shrank is one place, as is a value where most of it changed.
/// @param before The value before, or nullptr if there was none.
/// @param after The value after, or nullptr.
/// @param place Where they are.
/// @param changes Gets them, appended.
void addChanges(const json* before, const json* after, const std::string& place, std::vector<PlaceChange>& changes);

/// Puts a change into a state, making the objects around it if they aren't there.
/// @param state The state, or the part of one a device shares.
/// @param change The change.
/// @return Whether there was a place for it: false inside a value that isn't an object or a list, or for an item
///         that isn't there.
bool put(json& state, const PlaceChange& change);

/// The places of a set that aren't inside another of it.
/// @param places The places.
/// @return They, sorted.
[[nodiscard]] std::vector<std::string> outermost(const std::set<std::string, std::less<>>& places);

/// How many members the objects around places have in all: about what reading or writing the places costs, as the
/// members of an object are looked through one after the other.
/// @param state The state.
/// @param places The places.
/// @param most Where to stop counting.
/// @return It, or something more than `most`.
[[nodiscard]] std::size_t membersAround(const json& state, const std::vector<PlaceChange>& places, std::size_t most);

/// The place a conflict is judged at: a list changed on two sides is one conflict, whichever item each changed.
/// @param state The state.
/// @param place The place written.
/// @return The outermost list around it, else the place.
[[nodiscard]] std::string conflictPlace(const json& state, const std::string& place);

/// Changes as a message carries them.
/// @param changes The changes.
/// @return `[[place, value], [place]]`, with no value for a place that is gone.
[[nodiscard]] json toMessage(const std::vector<PlaceChange>& changes);

/// Reads changes a message carries.
/// @param value The value, from another device: anything.
/// @param most The most changes it may hold.
/// @return They; std::nullopt if it isn't a list of them, or is longer.
[[nodiscard]] std::optional<std::vector<PlaceChange>> changesIn(const json& value, std::size_t most);

} // namespace affresco::devices
