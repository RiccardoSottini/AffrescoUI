#pragma once

/// @file
/// format::HeldPlace: a text's place in the state, held while the lists on the way to it change.

#include "affresco/core/Json.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace affresco::format {

/// A place in the state that keeps naming the same record while others are added, removed or moved around it.
///
/// A path to a row ("state.notes[2].text") is a position once it is resolved: a row inserted above would leave it on
/// another record. Each record on the way is held by its own "id" or "ref" where it has one that no other in its list
/// has, and found again by it; a list without them must keep its size, and certain() is then false. Invariant: now()
/// never gives a place in another record of a list whose records have ids.
class HeldPlace {
public:
	/// Holds a place, if a text can go there.
	/// @param state The live state.
	/// @param place The place (statePointer()).
	/// @return It, or nullopt if what is there is neither a text nor null, or if nothing could be put there: inside a
	/// text or a number, or past a list's end.
	[[nodiscard]] static std::optional<HeldPlace> hold(const json& state, const json::json_pointer& place);
	/// Where it is now.
	/// @param state The live state.
	/// @return The place, or nullopt once it is gone: its record was removed, or a value on the way.
	[[nodiscard]] std::optional<json::json_pointer> now(const json& state) const;
	/// Whether each record on the way is held by its id: if not, now() may be another's place in a list that lost one
	/// record and got another, which only what is in it tells.
	/// @return true if each is.
	[[nodiscard]] bool certain() const noexcept;

private:
	/// One step of the way.
	struct Key {
		std::string name{};       ///< The key, or the position as the path writes it.
		bool listed = false;      ///< It is a position in a list.
		std::size_t position = 0; ///< The position it was, if it is one.
		std::size_t size = 0;     ///< The list's size then.
		std::string field{};      ///< What the record is known by, "id" or "ref"; empty if by nothing.
		json identity{};          ///< Its value.
	};

	/// Holds one step.
	/// @param at The value it leads into, an object or a list.
	/// @param name The key.
	/// @return The step, or nullopt for a position the list doesn't have.
	[[nodiscard]] static std::optional<Key> keyOf(const json& at, std::string name);
	/// The position a held record has now.
	/// @param list The list.
	/// @param key The step.
	/// @return It, or nullopt if it is gone.
	[[nodiscard]] static std::optional<std::size_t> positionOf(const json& list, const Key& key);

	std::vector<Key> keys_; ///< The way, from the state.
	std::size_t there_ = 0; ///< How many steps led to a value when it was held: they must lead to one still.
};

} // namespace affresco::format
