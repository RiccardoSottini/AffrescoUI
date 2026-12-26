/// @file
/// Which parts of a value came from another device: the parts at a place inside it, and those of a value put in
/// another.

#include "MarkedParts.hpp"

#include "Reads.hpp"

#include <algorithm>

namespace affresco::format {

namespace {

/// Takes the first key off a place.
/// @param place The place, not empty; what follows the key is left.
/// @return The key.
std::string_view takeKey(std::string_view& place) noexcept {
	place.remove_prefix(1); // the '/'
	const std::string_view key = place.substr(0, place.find('/'));
	place.remove_prefix(key.size());
	return key;
}

/// Adds a part, unless one added covers it.
/// @param parts The parts.
/// @param part The part.
void addPart(MarkedParts& parts, std::string part) {
	if(std::ranges::any_of(parts, [&](const std::string& other) { return contains(other, part); })) return;
	if(part.empty() || parts.size() >= maxMarkedParts) parts.assign(1, std::string());
	else parts.push_back(std::move(part));
}

} // namespace

MarkedParts partsWithin(const MarkedParts& parts, std::string_view place) {
	if(place.empty()) return parts;
	MarkedParts inside;
	for(const std::string& part : parts) {
		std::string_view left = part;
		std::string_view asked = place;
		bool same = true;
		while(same && !left.empty() && !asked.empty()) {
			const std::string_view key = takeKey(left);
			same = key == takeKey(asked) || key == anyKey;
		}
		if(same) addPart(inside, asked.empty() ? std::string(left) : std::string());
	}
	return inside;
}

void addParts(MarkedParts& parts, const MarkedParts& inside, std::string_view place) {
	for(const std::string& part : inside) addPart(parts, std::string(place) + part);
}

} // namespace affresco::format
