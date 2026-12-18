/// @file
/// The data records a collection's items are (ShapeInference.hpp, "Records.cpp"). An item is a record's when exactly
/// one data collection holds a record with its id and every field they share is equal; the collection is a
/// collection's record only when every sampled item with an id resolves to it. Records are looked up by id, never
/// searched.

#include "ShapeInference.hpp"

#include <affresco/data/Store.hpp>

#include <ranges>

namespace affresco::format::shapes {

namespace {

/// An item's id, as the store keys records.
/// @param item The item.
/// @param identity Its identity field.
/// @return The id, or std::nullopt if it has none.
std::optional<std::string> idOf(const json& item, std::string_view identity) {
	if(!item.is_object()) return std::nullopt;
	const auto value = item.find(identity);
	if(value == item.end()) return std::nullopt;
	if(value->is_string()) return value->get<std::string>();
	if(value->is_number_integer()) return value->dump();
	return std::nullopt;
}

/// Tells whether an item agrees with a record: every field they share but the identity is equal.
/// @param item The item.
/// @param record The record, as screens read it.
/// @param identity The item's identity field.
/// @return Whether it does.
bool agrees(const json& item, const json& record, std::string_view identity) {
	return std::ranges::all_of(item.items(), [&](const auto& field) {
		if(field.key() == identity) return true;
		const auto other = record.find(field.key());
		return other == record.end() || *other == field.value();
	});
}

/// The one data collection holding a record that an item is.
/// @param store The records.
/// @param item The item.
/// @param id Its id.
/// @param identity Its identity field.
/// @return The collection, or empty if none or more than one holds one.
std::string resolve(const data::Store& store, const json& item, const std::string& id, std::string_view identity) {
	std::string found;
	for(const auto& [collection, model] : store.models()) {
		const std::optional<data::Record> held = store.get(collection, id);
		if(!held) continue;
		if(!found.empty()) return {}; // two collections hold that id
		if(!agrees(item, held->toJson(), identity)) return {};
		found = collection;
	}
	return found;
}

} // namespace

std::string identityOf(const json& items, std::string_view key) {
	for(const std::string_view name : {std::string_view("id"), std::string_view("ref")}) {
		const bool every = std::ranges::all_of(items | std::views::take(sampleSize),
		                                       [&](const json& item) { return idOf(item, name).has_value(); });
		if(every && !items.empty()) return std::string(name);
	}
	return std::string(key);
}

std::string recordCollection(const data::Store& store, const json& items, std::string_view identity) {
	if(identity != "id" && identity != "ref") return {};
	std::string collection;
	for(const json& item : items | std::views::take(sampleSize)) {
		const std::optional<std::string> id = idOf(item, identity);
		if(!id) continue;
		const std::string found = resolve(store, item, *id, identity);
		if(found.empty() || (!collection.empty() && found != collection)) return {};
		collection = found;
	}
	return collection;
}

void mergeRecords(const data::Store& store, json& items, const std::string& collection, std::string_view identity) {
	for(json& item : items) {
		const std::optional<std::string> id = idOf(item, identity);
		if(!id) continue;
		const std::optional<data::Record> held = store.get(collection, *id);
		if(!held) continue;
		json record = held->toJson();
		for(auto& [name, value] : record.items())
			if(!item.contains(name)) item[name] = std::move(value);
	}
}

} // namespace affresco::format::shapes
