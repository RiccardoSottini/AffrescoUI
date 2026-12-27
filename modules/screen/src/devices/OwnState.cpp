/// @file
/// devices::ownState().

#include "OwnState.hpp"

#include "Limits.hpp"
#include "Messages.hpp"

#include <algorithm>
#include <string_view>
#include <utility>

namespace affresco::devices {

namespace {

/// A key as a JSON Pointer writes it.
/// @param key The key.
/// @return It.
std::string escaped(const std::string& key) {
	std::string text;
	for(const char character : key) {
		if(character == '~') text += "~0";
		else if(character == '/') text += "~1";
		else text += character;
	}
	return text;
}

} // namespace

std::vector<PlaceChange> ownState(const json& state, const std::vector<std::string>& apart,
                                  const std::function<bool(const json& value)>& keeps) {
	std::vector<PlaceChange> own;
	std::size_t left = ContinueLimits::stateBytes;
	std::vector<std::pair<std::string, const json*>> pending{{std::string(), &state}};
	while(!pending.empty() && own.size() < ContinueLimits::places) {
		const auto [place, value] = std::move(pending.back());
		pending.pop_back();
		const auto within = [&place](const std::string& other) { return isWithin(place, other); };
		const auto around = [&place](const std::string& other) { return isWithin(other, place); };
		if(!place.empty() && std::ranges::any_of(apart, within)) continue;
		if(place.empty() || std::ranges::any_of(apart, around)) { // some of it: what is in it, one by one
			if(!value->is_object()) continue;
			for(const auto& [key, inside] : value->items()) pending.emplace_back(place + "/" + escaped(key), &inside);
			continue;
		}
		const std::size_t bytes = format::approximateBytes(*value, left);
		if(bytes >= left || keeps(*value)) continue;
		left -= bytes;
		own.push_back({place, *value});
	}
	return own;
}

} // namespace affresco::devices
