/// @file
/// format::HeldPlace: each record on the way known by its id, and found again.

#include "HeldPlace.hpp"

#include <algorithm>
#include <charconv>
#include <string_view>
#include <system_error>
#include <utility>

namespace affresco::format {

namespace {

/// A list's position, as a path writes it.
/// @param name The key.
/// @return The position, or nullopt if it isn't one.
std::optional<std::size_t> positionIn(const std::string& name) {
	std::size_t position = 0;
	const char* const end = name.data() + name.size();
	const auto [stopped, error] = std::from_chars(name.data(), end, position);
	return error == std::errc{} && stopped == end && !name.empty() ? std::optional(position) : std::nullopt;
}

/// How many records of a list have a value under a field.
/// @param list The list.
/// @param field The field.
/// @param identity The value.
/// @return The number.
std::ptrdiff_t having(const json& list, std::string_view field, const json& identity) {
	return std::ranges::count_if(list, [&](const json& item) {
		if(!item.is_object()) return false;
		const auto found = item.find(field);
		return found != item.end() && *found == identity;
	});
}

} // namespace

std::optional<HeldPlace::Key> HeldPlace::keyOf(const json& at, std::string name) {
	Key key;
	key.name = std::move(name);
	if(!at.is_array()) return key;
	const std::optional<std::size_t> position = positionIn(key.name);
	if(!position || *position >= at.size()) return std::nullopt;
	key.listed = true;
	key.position = *position;
	key.size = at.size();
	const json& item = at[*position];
	for(const char* const field : {"id", "ref"}) {
		if(!item.is_object() || !item.contains(field)) continue;
		const json& identity = item[field];
		if((!identity.is_string() && !identity.is_number()) || having(at, field, identity) != 1) continue;
		key.field = field;
		key.identity = identity;
		break;
	}
	return key;
}

std::optional<HeldPlace> HeldPlace::hold(const json& state, const json::json_pointer& place) {
	std::vector<std::string> names;
	for(json::json_pointer rest = place; !rest.empty(); rest.pop_back()) names.push_back(rest.back());
	std::ranges::reverse(names);

	HeldPlace held;
	const json* at = &state; // nullptr once nothing is there: the rest is made when the text is put
	for(std::string& name : names) {
		if(at && at->is_null()) at = nullptr;
		if(!at) {
			held.keys_.emplace_back().name = std::move(name);
			continue;
		}
		if(!at->is_object() && !at->is_array()) return std::nullopt;
		std::optional<Key> key = keyOf(*at, std::move(name));
		if(!key) return std::nullopt;
		if(key->listed) at = &(*at)[key->position];
		else if(const auto found = at->find(key->name); found != at->end()) at = &*found;
		else at = nullptr;
		if(at) ++held.there_;
		held.keys_.push_back(*std::move(key));
	}
	if(at && !at->is_string() && !at->is_null()) return std::nullopt;
	return held;
}

std::optional<std::size_t> HeldPlace::positionOf(const json& list, const Key& key) {
	if(key.field.empty()) return list.size() == key.size ? std::optional(key.position) : std::nullopt;
	if(having(list, key.field, key.identity) != 1) return std::nullopt;
	for(std::size_t position = 0; position < list.size(); ++position) {
		const json& item = list[position];
		if(item.is_object() && item.contains(key.field) && item[key.field] == key.identity) return position;
	}
	return std::nullopt;
}

std::optional<json::json_pointer> HeldPlace::now(const json& state) const {
	json::json_pointer place;
	const json* at = &state;
	for(std::size_t step = 0; step < keys_.size(); ++step) {
		const Key& key = keys_[step];
		if(at && key.listed) {
			const std::optional<std::size_t> position =
			    at->is_array() ? positionOf(*at, key) : std::optional<std::size_t>();
			if(!position) return std::nullopt;
			place /= *position;
			at = &(*at)[*position];
			continue;
		}
		place /= key.name;
		const bool inside = at && at->is_object() && at->contains(key.name);
		if(!inside && step < there_) return std::nullopt;
		at = inside ? &(*at)[key.name] : nullptr;
	}
	return place;
}

bool HeldPlace::certain() const noexcept {
	return std::ranges::none_of(keys_, [](const Key& key) { return key.listed && key.field.empty(); });
}

} // namespace affresco::format
