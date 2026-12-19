/// @file
/// format::Wires (Wires.hpp): the catalogue of what a wire between two parts can do, with the format's own behaviour,
/// "filter" (a text input narrows a list).

#include "affresco/format/Wires.hpp"

#include <algorithm>
#include <array>

namespace affresco::format {

namespace {

/// The roles a `filter` matches the text against (SCREEN_FORMAT.md, "Every type").
constexpr std::array<std::string_view, 3> filteredRoles{"title", "description", "tags"};

} // namespace

Wires::Wires() { registerWire({.behaviour = "filter", .label = "Filter the list"}, filterMatches); }

void Wires::registerWire(WireOffer offer, WireMatcher matches) {
	const auto known = std::ranges::find(
	    behaviours_, offer.behaviour, [](const std::pair<WireOffer, WireMatcher>& one) { return one.first.behaviour; });
	if(known != behaviours_.end()) {
		*known = {std::move(offer), std::move(matches)};
		return;
	}
	behaviours_.emplace_back(std::move(offer), std::move(matches));
}

std::vector<WireOffer> Wires::offers(const Shape* from, const Shape* to, std::string_view fromKind,
                                     std::string_view toKind) const {
	const WireEnd start{from, fromKind};
	const WireEnd end{to, toKind};
	std::vector<WireOffer> result;
	for(const auto& [offer, matches] : behaviours_)
		if(matches && matches(start, end)) result.push_back(offer);
	return result;
}

bool filterMatches(const WireEnd& from, const WireEnd& to) {
	if(from.kind != "textarea" || !to.shape || to.shape->kind != ShapeKind::Records) return false;
	return std::ranges::any_of(filteredRoles, [&](std::string_view role) { return to.shape->roles.contains(role); });
}

} // namespace affresco::format
