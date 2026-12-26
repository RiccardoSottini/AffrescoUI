/// @file
/// data::Store: what a second store of the same app needs, on another device it is open on: the records written
/// since a change, records with their places, and taking another store's records as they are.

#include "StoreImpl.hpp"

#include <algorithm>
#include <format>
#include <map>
#include <set>
#include <utility>

namespace affresco::data {

namespace {

/// A row as a placed record.
/// @param model Its model.
/// @param row The row.
/// @return The record.
PlacedRecord placedOf(const Model& model, Row row) {
	const std::int64_t sequence = row.sequence;
	return {sequence, Store::Impl::recordOf(model, std::move(row))};
}

/// Moves the row at a sequence to the end, if one is there.
/// @param impl The store.
/// @param sequence The sequence.
/// @param changed Gets the row's collection.
void makeRoom(Store::Impl& impl, std::int64_t sequence, std::set<std::string>& changed) {
	std::string collection;
	std::string id;
	{
		const Prepared read(impl, "SELECT collection, id FROM records WHERE seq = ?1");
		read->bind(1, sequence);
		if(!read->step()) return;
		collection = read->text(0);
		id = read->text(1);
	}
	const Prepared move(impl, "UPDATE records SET seq = (SELECT MAX(seq) + 1 FROM records) WHERE seq = ?1");
	move->bind(1, sequence).run();
	impl.touch(collection, id, true); // its place in the stored order differs
	changed.insert(std::move(collection));
}

/// Stores a record at its place, whatever row of its id was here.
/// @param impl The store.
/// @param model The collection's model.
/// @param placed The record.
/// @param changed Gets the collections of the rows it moved.
/// @throws DataError "invalid" if it doesn't fit the model.
void put(Store::Impl& impl, const Model& model, const PlacedRecord& placed, std::set<std::string>& changed) {
	const Record& record = placed.record;
	const std::string where = std::format("{}[{}]", model.name, record.id);
	if(!isRecordId(record.id)) throw DataError("invalid", model.name + ": a record's id is malformed");
	if(placed.sequence <= 0) throw DataError("invalid", where + ": its place is malformed");
	Row row{placed.sequence, record.id, record.created, record.updated, validateRecord(model, record.fields, where)};
	const std::optional<Row> before = impl.row(model.name, record.id);
	if(before && before->sequence == placed.sequence && before->created == record.created) {
		impl.writeBody(model.name, row);
		return;
	}
	if(before) impl.deleteRow(model.name, record.id);
	makeRoom(impl, placed.sequence, changed);
	impl.insertRow(model.name, row);
}

/// The ids of a collection's rows that a list of records doesn't have.
/// @param impl The store.
/// @param collection The collection.
/// @param records The records.
/// @return The ids.
std::vector<std::string> othersThan(Store::Impl& impl, const std::string& collection,
                                    const std::vector<PlacedRecord>& records) {
	std::set<std::string_view> kept;
	for(const PlacedRecord& placed : records) kept.insert(placed.record.id);
	std::vector<std::string> others;
	const Prepared read(impl, "SELECT id FROM records WHERE collection = ?1");
	read->bind(1, collection);
	while(read->step())
		if(std::string id = read->text(0); !kept.contains(id)) others.push_back(std::move(id));
	return others;
}

} // namespace

std::optional<std::vector<WrittenRecord>> Store::writtenSince(std::uint64_t since) const {
	const Impl& impl = *impl_;
	if(since < impl.touchesFrom || since > impl.changes) return std::nullopt;
	std::vector<WrittenRecord> written;
	std::map<std::pair<std::string_view, std::string_view>, std::size_t> seen; // where each is in `written`
	for(auto it = impl.touches.rbegin(); it != impl.touches.rend() && it->change >= since; ++it) {
		if(it->id.empty()) return std::nullopt; // the models followed
		const auto [at, first] = seen.try_emplace({it->collection, it->id}, written.size());
		if(first) written.push_back({it->collection, it->id, it->made});
		else written[at->second].made = it->made; // an older write than the one before
	}
	return written;
}

std::optional<PlacedRecord> Store::placed(const std::string& collection, const std::string& id) const {
	const auto model = impl_->models.find(collection);
	if(model == impl_->models.end()) return std::nullopt;
	std::optional<Row> row = impl_->row(collection, id);
	if(!row) return std::nullopt;
	return placedOf(model->second, std::move(*row));
}

std::vector<PlacedRecord> Store::placedAfter(const std::string& collection, std::int64_t after,
                                             std::size_t count) const {
	std::vector<PlacedRecord> records;
	const auto model = impl_->models.find(collection);
	if(model == impl_->models.end()) return records;
	for(Row& row : impl_->rows(collection, after, count)) records.push_back(placedOf(model->second, std::move(row)));
	return records;
}

void Store::replicate(const std::string& collection, const std::vector<PlacedRecord>& records,
                      const std::vector<std::string>& gone, bool whole) {
	Impl& impl = *impl_;
	const Model& model = impl.modelOf(collection, collection);
	std::set<std::string> changed = {collection};
	sql::Transaction transaction(impl.db);
	if(whole)
		for(const std::string& id : othersThan(impl, collection, records)) impl.deleteRow(collection, id);
	for(const std::string& id : gone)
		if(impl.row(collection, id)) impl.deleteRow(collection, id);
	for(const PlacedRecord& placed : records) put(impl, model, placed, changed);
	transaction.commit();
	for(const std::string& name : changed) notify(name);
}

} // namespace affresco::data
