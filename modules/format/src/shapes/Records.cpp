/// @file
/// The data records a collection's items are (ShapeInference.hpp, "Records.cpp"). An item is a record's when exactly
/// one data collection holds a record with its id and every field they share is equal; the collection is a
/// collection's record only when every sampled item with an id resolves to it. Records are looked up by id, never
/// searched.

#include "ShapeInference.hpp"

#include "DataLayer.hpp"

#include <affresco/data/Store.hpp>

#include <ranges>
#include <unordered_set>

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
/// @param records The records.
/// @param item The item.
/// @param id Its id.
/// @param identity Its identity field.
/// @return The collection, or empty if none or more than one holds one.
std::string resolve(Records& records, const json& item, const std::string& id, std::string_view identity) {
	std::string found;
	for(const auto& [collection, model] : records.store().models()) {
		const json* held = records.get(collection, id);
		if(!held) continue;
		if(!found.empty()) return {}; // two collections hold that id
		if(!agrees(item, *held, identity)) return {};
		found = collection;
	}
	return found;
}

/// The ids of items, as the store keys records.
/// @param items The items.
/// @param identity Their identity field.
/// @param most The most items read.
/// @return The ids of those that have one.
std::vector<std::string> idsOf(const json& items, std::string_view identity, std::size_t most) {
	std::vector<std::string> ids;
	for(const json& item : items | std::views::take(most))
		if(std::optional<std::string> id = idOf(item, identity)) ids.push_back(std::move(*id));
	return ids;
}

} // namespace

void Records::read(const std::string& collection, std::span<const std::string> ids) {
	std::unordered_set<std::string_view> missing;
	for(const std::string& id : ids)
		if(read_.try_emplace(std::pair(collection, id)).second) missing.insert(id); // none, until it is read
	if(missing.empty()) return;
	if(const json* current = data_.currentRecords(collection)) {
		for(const json& record : *current) {
			const auto id = record.find("id");
			if(id != record.end() && id->is_string() && missing.erase(id->get_ref<const std::string&>()) != 0)
				read_[std::pair(collection, id->get<std::string>())] = record;
		}
		if(current->size() < data::Limits::queryResults) return; // all of them: the others aren't stored
	}
	readStored(collection, missing);
}

void Records::readStored(const std::string& collection, const std::unordered_set<std::string_view>& ids) {
	constexpr std::size_t perQuery = 1000; // well within data::Limits::queryResults
	json some = json::array();
	const auto run = [&] {
		const json query{{"from", collection}, {"where", {{"id", {{"in", std::move(some)}}}}}, {"limit", perQuery}};
		for(json& record : store_.run(query, "shapes")) {
			std::string id = record["id"].get<std::string>();
			read_[std::pair(collection, std::move(id))] = std::move(record);
		}
		some = json::array();
	};
	for(const std::string_view id : ids) {
		some.push_back(id);
		if(some.size() == perQuery) run();
	}
	if(!some.empty()) run();
}

const json* Records::get(const std::string& collection, const std::string& id) {
	auto known = read_.find(std::pair(collection, id));
	if(known == read_.end()) {
		std::optional<json> record;
		if(const std::optional<data::Record> held = store_.get(collection, id)) record = held->toJson();
		known = read_.emplace(std::pair(collection, id), std::move(record)).first;
	}
	return known->second ? &*known->second : nullptr;
}

std::string identityOf(const json& items, std::string_view key) {
	for(const std::string_view name : {std::string_view("id"), std::string_view("ref")}) {
		const bool every = std::ranges::all_of(items | std::views::take(sampleSize),
		                                       [&](const json& item) { return idOf(item, name).has_value(); });
		if(every && !items.empty()) return std::string(name);
	}
	return std::string(key);
}

std::string recordCollection(Records& records, const json& items, std::string_view identity) {
	if(identity != "id" && identity != "ref") return {};
	const std::vector<std::string> ids = idsOf(items, identity, sampleSize);
	for(const auto& [name, model] : records.store().models()) records.read(name, ids); // a query each, not one per id
	std::string collection;
	for(const json& item : items | std::views::take(sampleSize)) {
		const std::optional<std::string> id = idOf(item, identity);
		if(!id) continue;
		const std::string found = resolve(records, item, *id, identity);
		if(found.empty() || (!collection.empty() && found != collection)) return {};
		collection = found;
	}
	return collection;
}

void mergeRecords(Records& records, json& items, const std::string& collection, std::string_view identity) {
	records.read(collection, idsOf(items, identity, items.size()));
	for(json& item : items) {
		const std::optional<std::string> id = idOf(item, identity);
		if(!id) continue;
		const json* held = records.get(collection, *id);
		if(!held) continue;
		for(const auto& [name, value] : held->items())
			if(!item.contains(name)) item[name] = value;
	}
}

} // namespace affresco::format::shapes
