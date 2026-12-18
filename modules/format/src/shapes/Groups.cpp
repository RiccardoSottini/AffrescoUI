/// @file
/// How a collection is grouped by an outer list (ShapeInference.hpp, "Groups.cpp"): a board's cards by its columns.
/// The field is the one whose value, on every inner item, is its outer row: the outer item, its `id`, `key`, `name`
/// or `value`, or the outer row's number.

#include "ShapeInference.hpp"

#include <algorithm>
#include <array>
#include <functional>

namespace affresco::format::shapes {

namespace {

/// The keys of an outer item that may stand for it in an inner item, after the item itself.
constexpr std::array<std::string_view, 4> standIns{"id", "key", "name", "value"};

/// What stands for an outer row in its inner items: the item, one of its keys, or its number.
using StandIn = std::function<std::optional<json>(const OuterRow& row)>;

/// The ways an outer row may be named in its inner items, in the order they are tried.
/// @return Them.
std::vector<StandIn> standInsOf() {
	std::vector<StandIn> ways;
	ways.emplace_back([](const OuterRow& row) -> std::optional<json> {
		if(row.item.is_object() || row.item.is_array() || row.item.is_null()) return std::nullopt;
		return row.item;
	});
	for(const std::string_view key : standIns)
		ways.emplace_back([key](const OuterRow& row) -> std::optional<json> {
			if(!row.item.is_object()) return std::nullopt;
			const auto value = row.item.find(key);
			if(value == row.item.end() || value->is_null() || value->is_structured()) return std::nullopt;
			return *value;
		});
	ways.emplace_back([](const OuterRow& row) -> std::optional<json> { return json(row.index); });
	return ways;
}

/// Tells whether a field of the inner items names their outer row in one way, on every inner item.
/// @param rows The outer rows.
/// @param field The field.
/// @param way The way.
/// @return Whether it does, with at least two outer rows holding inner items.
bool names(std::span<const OuterRow> rows, const std::string& field, const StandIn& way) {
	std::size_t holding = 0;
	for(const OuterRow& row : rows) {
		if(row.inner.empty()) continue;
		const std::optional<json> standIn = way(row);
		if(!standIn) return false;
		for(const json& item : row.inner) {
			if(!item.is_object()) return false;
			const auto value = item.find(field);
			if(value == item.end() || *value != *standIn) return false;
		}
		++holding;
	}
	return holding >= 2;
}

} // namespace

std::optional<std::string> groupField(std::span<const OuterRow> rows) {
	const auto first = std::ranges::find_if(rows, [](const OuterRow& row) { return !row.inner.empty(); });
	if(first == rows.end() || !first->inner.front().is_object()) return std::nullopt;
	const std::vector<StandIn> ways = standInsOf();
	for(const StandIn& way : ways)
		for(const auto& [field, value] : first->inner.front().items())
			if(names(rows, field, way)) return field;
	return std::nullopt;
}

std::vector<std::string> groupLabels(std::span<const OuterRow> rows, std::string_view title) {
	std::vector<std::string> labels;
	labels.reserve(rows.size());
	for(const OuterRow& row : rows) {
		const json* label = &row.item;
		if(!title.empty() && row.item.is_object())
			if(const auto found = row.item.find(title); found != row.item.end()) label = &*found;
		labels.push_back(label->is_string()                           ? label->get<std::string>()
		                 : label->is_primitive() && !label->is_null() ? label->dump()
		                                                              : std::string());
	}
	return labels;
}

} // namespace affresco::format::shapes
