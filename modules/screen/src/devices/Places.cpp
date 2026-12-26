/// @file
/// devices: comparing, reading and writing the places of a state (Places.hpp).

#include "Places.hpp"

#include <algorithm>
#include <iterator>
#include <unordered_map>
#include <utility>

namespace affresco::devices {

namespace {

constexpr std::size_t maxMembers = 32;      ///< Members of one object that change one by one; more make one change.
constexpr std::size_t maxPlaceBytes = 2048; ///< The longest place a message may name.
constexpr std::size_t maxPlaceKeys = 64;    ///< The deepest one.

/// A key as a JSON Pointer writes it (RFC 6901).
/// @param key The key.
/// @return It, with "~" and "/" escaped.
std::string escaped(std::string_view key) {
	std::string text;
	for(const char c : key) {
		if(c == '~') text += "~0";
		else if(c == '/') text += "~1";
		else text += c;
	}
	return text;
}

/// The keys of a place, unescaped.
/// @param place The place.
/// @return Them, outermost first; std::nullopt if it isn't a JSON Pointer.
std::optional<std::vector<std::string>> keysOf(std::string_view place) {
	std::vector<std::string> keys;
	if(!place.empty() && place.front() != '/') return std::nullopt;
	for(std::size_t i = 0; i < place.size(); ++i) {
		if(place[i] == '/') {
			keys.emplace_back();
			continue;
		}
		if(place[i] != '~') {
			keys.back() += place[i];
			continue;
		}
		++i;
		if(i == place.size() || (place[i] != '0' && place[i] != '1')) return std::nullopt;
		keys.back() += place[i] == '0' ? '~' : '/';
	}
	return keys;
}

/// The index a key names in a list.
/// @param key The key.
/// @param size The list's length.
/// @return It, or std::nullopt if the list has no such item.
std::optional<std::size_t> indexOf(const std::string& key, std::size_t size) {
	if(key.empty() || key.size() > 9 || key.find_first_not_of("0123456789") != std::string::npos ||
	   (key.size() > 1 && key.front() == '0'))
		return std::nullopt;
	const std::size_t index = std::stoul(key);
	return index < size ? std::optional(index) : std::nullopt;
}

/// What a key of an object or a list holds.
/// @param around The object or list.
/// @param key The key.
/// @return It, or nullptr.
const json* childOf(const json& around, const std::string& key) {
	if(around.is_object()) {
		const auto found = around.find(key);
		return found == around.end() ? nullptr : &*found;
	}
	if(!around.is_array()) return nullptr;
	const std::optional<std::size_t> index = indexOf(key, around.size());
	return index ? &around[*index] : nullptr;
}

/// An object's members, each found in the same time however many there are.
class Members {
public:
	/// Those of an object.
	/// @param object The object; outlives this.
	explicit Members(const json& object) : object_(object) {
		if(object.size() < indexed) return;
		for(const auto& [key, value] : object.items()) index_.emplace(key, &value);
	}
	/// Finds one.
	/// @param key Its key.
	/// @return It, or nullptr.
	[[nodiscard]] const json* find(const std::string& key) const {
		if(object_.size() < indexed) {
			const auto found = object_.find(key);
			return found == object_.end() ? nullptr : &*found;
		}
		const auto found = index_.find(key);
		return found == index_.end() ? nullptr : found->second;
	}

private:
	static constexpr std::size_t indexed = 16; ///< Members from which an index is worth making.

	const json& object_;                                      ///< The object.
	std::unordered_map<std::string_view, const json*> index_; ///< Its members, if there are many.
};

/// Adds what differs between two objects.
/// @param before One.
/// @param after The other.
/// @param place Where they are.
/// @param changes Gets it.
void addObjectChanges(const json& before, const json& after, const std::string& place,
                      std::vector<PlaceChange>& changes) {
	std::vector<PlaceChange> found;
	std::size_t members = 0;
	const Members old(before);
	const Members now(after);
	for(const auto& [key, value] : after.items()) {
		const json* was = old.find(key);
		if(was && *was == value) continue;
		++members;
		addChanges(was, &value, place + "/" + escaped(key), found);
	}
	for(const auto& [key, value] : before.items())
		if(!now.find(key)) {
			++members;
			found.push_back({place + "/" + escaped(key), std::nullopt});
		}
	if(members > maxMembers) changes.push_back({place, after});
	else std::ranges::move(found, std::back_inserter(changes));
}

/// Adds what differs between two lists of one length.
/// @param before One.
/// @param after The other.
/// @param place Where they are.
/// @param changes Gets it.
void addListChanges(const json& before, const json& after, const std::string& place,
                    std::vector<PlaceChange>& changes) {
	std::vector<std::size_t> differ;
	for(std::size_t i = 0; i < after.size(); ++i)
		if(before[i] != after[i]) differ.push_back(i);
	if(differ.size() > maxMembers || differ.size() * 2U > after.size() + 1U) {
		changes.push_back({place, after});
		return;
	}
	for(const std::size_t i : differ) addChanges(&before[i], &after[i], place + "/" + std::to_string(i), changes);
}

} // namespace

const json* valueAt(const json& state, std::string_view place) {
	const std::optional<std::vector<std::string>> keys = keysOf(place);
	if(!keys) return nullptr;
	const json* value = &state;
	for(const std::string& key : *keys)
		if(value = childOf(*value, key); !value) return nullptr;
	return value;
}

bool isWithin(std::string_view place, std::string_view around) noexcept {
	return place.starts_with(around) && (place.size() == around.size() || place[around.size()] == '/');
}

bool meet(std::string_view a, std::string_view b) noexcept { return isWithin(a, b) || isWithin(b, a); }

// NOLINTNEXTLINE(misc-no-recursion): as deep as the state, which maxDocumentNesting bounds
void addChanges(const json* before, const json* after, const std::string& place, std::vector<PlaceChange>& changes) {
	if(!before && !after) return;
	if(!after) {
		changes.push_back({place, std::nullopt});
		return;
	}
	if(before && *before == *after) return;
	if(before && before->is_object() && after->is_object()) addObjectChanges(*before, *after, place, changes);
	else if(before && before->is_array() && after->is_array() && before->size() == after->size())
		addListChanges(*before, *after, place, changes);
	else changes.push_back({place, *after});
}

bool put(json& state, const PlaceChange& change) {
	std::optional<std::vector<std::string>> keys = keysOf(change.place);
	if(!keys || keys->empty()) return false;
	const std::string last = std::move(keys->back());
	keys->pop_back();
	json* around = &state;
	for(const std::string& key : *keys) {
		json* next = const_cast<json*>(childOf(*around, key)); // NOLINT(cppcoreguidelines-pro-type-const-cast)
		if(!next) {
			if(!change.value) return true; // nothing there to remove
			if(!around->is_object()) return false;
			next = &((*around)[key] = json::object());
		}
		around = next;
	}
	if(around->is_object()) {
		if(const auto found = around->find(last); found != around->end()) {
			if(change.value) *found = *change.value;
			else around->erase(found);
		} else if(change.value) {
			around->push_back({last, *change.value});
		}
		return true;
	}
	const std::optional<std::size_t> index = around->is_array() ? indexOf(last, around->size()) : std::nullopt;
	if(!index || !change.value) return false; // a list that shrank travels whole
	(*around)[*index] = *change.value;
	return true;
}

std::vector<std::string> outermost(const std::set<std::string, std::less<>>& places) {
	std::vector<std::string> kept;
	for(const std::string& place : places) {
		bool inside = false;
		for(std::size_t slash = place.rfind('/'); slash != std::string::npos && slash > 0 && !inside;
		    slash = place.rfind('/', slash - 1))
			inside = places.contains(std::string_view(place).substr(0, slash));
		if(!inside) kept.push_back(place);
	}
	return kept;
}

std::size_t membersAround(const json& state, const std::vector<PlaceChange>& places, std::size_t most) {
	std::size_t members = 0;
	for(const PlaceChange& change : places) {
		const std::vector<std::string> keys = keysOf(change.place).value_or(std::vector<std::string>());
		const json* around = &state;
		for(std::size_t i = 0; around && i < keys.size(); ++i) {
			members += around->is_object() ? around->size() : 1;
			if(members > most) return members;
			around = childOf(*around, keys[i]);
		}
	}
	return members;
}

std::string conflictPlace(const json& state, const std::string& place) {
	const std::optional<std::vector<std::string>> keys = keysOf(place);
	if(!keys) return place;
	const json* value = &state;
	std::string outer;
	for(const std::string& key : *keys) {
		if(value->is_array()) return outer;
		value = childOf(*value, key);
		if(!value) return place;
		outer += "/" + escaped(key);
	}
	return place;
}

json toMessage(const std::vector<PlaceChange>& changes) {
	json message = json::array();
	for(const PlaceChange& change : changes)
		message.push_back(change.value ? json::array({change.place, *change.value}) : json::array({change.place}));
	return message;
}

std::optional<std::vector<PlaceChange>> changesIn(const json& value, std::size_t most) {
	if(!value.is_array() || value.size() > most) return std::nullopt;
	std::vector<PlaceChange> changes;
	for(const json& entry : value) {
		if(!entry.is_array() || entry.empty() || entry.size() > 2 || !entry[0].is_string()) return std::nullopt;
		const std::string& place = entry[0].get_ref<const std::string&>();
		if(place.size() < 2 || place.size() > maxPlaceBytes) return std::nullopt;
		const std::optional<std::vector<std::string>> keys = keysOf(place);
		if(!keys || keys->size() > maxPlaceKeys) return std::nullopt;
		changes.push_back({place, entry.size() == 2 ? std::optional(entry[1]) : std::nullopt});
	}
	return changes;
}

} // namespace affresco::devices
