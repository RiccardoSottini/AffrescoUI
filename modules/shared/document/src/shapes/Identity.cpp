/// @file
/// What identifies a collection's items (ShapeInference.hpp, "Identity.cpp").

#include "ShapeInference.hpp"

#include <algorithm>
#include <ranges>

namespace affresco::format::shapes {

std::optional<std::string> idOf(const json& item, std::string_view identity) {
	if(!item.is_object()) return std::nullopt;
	const auto value = item.find(identity);
	if(value == item.end()) return std::nullopt;
	if(value->is_string()) return value->get<std::string>();
	if(value->is_number_integer()) return value->dump();
	return std::nullopt;
}

std::string identityOf(const json& items, std::string_view key) {
	for(const std::string_view name : {std::string_view("id"), std::string_view("ref")}) {
		const bool every = std::ranges::all_of(items | std::views::take(sampleSize),
		                                       [&](const json& item) { return idOf(item, name).has_value(); });
		if(every && !items.empty()) return std::string(name);
	}
	return std::string(key);
}

} // namespace affresco::format::shapes
