/// @file
/// data::Store: what a second store of the same app needs, on another device it is open on: the records written
/// since a change, records with their places, and taking another store's records, as they are or as its writes.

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

/// Whether two rows of a record hold the same.
/// @param model Its model.
/// @param a One.
/// @param b The other.
/// @return Whether the fields the model declares are equal.
bool sameFields(const Model& model, const Row& a, const Row& b) {
	return Store::Impl::recordOf(model, a).fields == Store::Impl::recordOf(model, b).fields;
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
	if(!before || !sameFields(model, *before, row)) impl.changedElsewhere(model.name, record.id);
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
/// @param besides More ids to leave out.
/// @return The ids.
std::vector<std::string> othersThan(Store::Impl& impl, const std::string& collection,
                                    const std::vector<PlacedRecord>& records, const std::vector<std::string>& besides) {
	std::set<std::string_view> kept(besides.begin(), besides.end());
	for(const PlacedRecord& placed : records) kept.insert(placed.record.id);
	std::vector<std::string> others;
	const Prepared read(impl, "SELECT id FROM records WHERE collection = ?1");
	read->bind(1, collection);
	while(read->step())
		if(std::string id = read->text(0); !kept.contains(id)) others.push_back(std::move(id));
	return others;
}

/// Marks a store's writes as another device's, and in a group of their own, while it lives.
class Elsewhere {
public:
	/// Begins.
	/// @param impl The store; outlives this.
	explicit Elsewhere(Store::Impl& impl) : impl_(impl), group_(std::exchange(impl.group, 0)) {
		++impl_.batches;
		impl_.elsewhere = true;
	}
	/// Goes on with the group that was open.
	~Elsewhere() {
		impl_.elsewhere = false;
		--impl_.batches;
		impl_.group = group_;
	}
	Elsewhere(const Elsewhere&) = delete;
	Elsewhere& operator=(const Elsewhere&) = delete;
	Elsewhere(Elsewhere&&) = delete;
	Elsewhere& operator=(Elsewhere&&) = delete;

private:
	Store::Impl& impl_;  ///< The store.
	std::int64_t group_; ///< The group that was open.
};

/// Stores what another device holds in a record, its references and unique fields not checked yet.
/// @param impl The store.
/// @param sent The record, with its fields.
/// @param author Who.
/// @return Whether anything differs now.
/// @throws DataError "model", "invalid" or "limit".
bool takeFields(Store::Impl& impl, const SentRecord& sent, const std::string& author) {
	const std::string where = sent.collection + "[" + sent.id + "]";
	const Model& model = impl.modelOf(sent.collection, where);
	if(!isRecordId(sent.id)) throw DataError("invalid", sent.collection + ": a record's id is malformed");
	json declared = validateRecord(model, sent.fields.value_or(json::object()), where);
	const std::int64_t now = impl.clock();
	const std::optional<Row> before = impl.row(sent.collection, sent.id);
	if(!before) {
		Row row{0, sent.id, now, now, std::move(declared)};
		impl.insertRow(sent.collection, row);
		impl.journal(author, "insert", sent.collection, sent.id, row.sequence, nullptr, rowJson(row));
		return true;
	}
	Row row = *before;
	for(const std::string& name : model.order) row.body.erase(name); // the undeclared ones stay, unread
	for(const auto& [name, value] : declared.items()) row.body[name] = value;
	if(sameFields(model, *before, row)) return false;
	row.updated = now;
	impl.writeBody(sent.collection, row);
	impl.journal(author, "update", sent.collection, sent.id, row.sequence, rowJson(*before), rowJson(row));
	return true;
}

} // namespace

std::optional<std::vector<WrittenRecord>> Store::writtenSince(std::uint64_t since) const {
	const Impl& impl = *impl_;
	if(since < impl.touchesFrom || since > impl.changes) return std::nullopt;
	std::vector<WrittenRecord> written;
	std::map<std::pair<std::string_view, std::string_view>, std::size_t> seen; // where each is in `written`
	for(auto it = impl.touches.rbegin(); it != impl.touches.rend() && it->change >= since; ++it) {
		if(it->id.empty()) continue; // the models followed: the records that changed are named beside it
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
                      const std::vector<std::string>& gone, bool whole, const std::vector<std::string>& kept) {
	Impl& impl = *impl_;
	// Places are another store's numbers: in a database with others writing it, one could be given to two records
	if(impl.db.engine()) throw DataError("model", collection + ": only a SQLite store takes another's places");
	const Model& model = impl.modelOf(collection, collection);
	std::set<std::string> changed = {collection};
	sql::Transaction transaction(impl.db);
	std::vector<std::string> removed = whole ? othersThan(impl, collection, records, kept) : std::vector<std::string>();
	for(const std::string& id : gone)
		if(impl.row(collection, id)) removed.push_back(id);
	for(const std::string& id : removed) {
		impl.changedElsewhere(collection, id);
		impl.deleteRow(collection, id);
	}
	for(const PlacedRecord& placed : records) put(impl, model, placed, changed);
	transaction.commit();
	for(const std::string& name : changed) notify(name);
}

void Store::take(const std::vector<SentRecord>& records, const std::string& author) {
	Impl& impl = *impl_;
	std::set<std::string> touched;
	{
		const Elsewhere elsewhere(impl);
		sql::Transaction transaction(impl.db, sql::Holds::Records);
		for(const SentRecord& sent : records)
			if(sent.fields && takeFields(impl, sent, author)) touched.insert(sent.collection);
		std::vector<const SentRecord*> removed;
		for(const SentRecord& sent : records) {
			if(sent.fields) continue;
			static_cast<void>(impl.modelOf(sent.collection, sent.collection));
			const std::optional<Row> row = impl.row(sent.collection, sent.id);
			if(!row) continue; // gone already
			impl.deleteRow(sent.collection, sent.id);
			impl.journal(author, "delete", sent.collection, sent.id, row->sequence, rowJson(*row), nullptr);
			touched.insert(sent.collection);
			removed.push_back(&sent);
		}
		// With everything in: a record and what it refers to may come in any order, and go together
		for(const SentRecord* sent : removed) impl.releaseReferences(sent->collection, sent->id, author, touched);
		for(const SentRecord& sent : records) {
			if(!sent.fields) continue;
			const std::string where = sent.collection + "[" + sent.id + "]";
			const Model& model = impl.modelOf(sent.collection, where);
			if(const std::optional<Row> row = impl.row(sent.collection, sent.id))
				impl.checkLinks(model, Impl::recordOf(model, *row).fields, sent.id, where);
		}
		transaction.commit();
	}
	for(const std::string& name : touched) notify(name);
}

} // namespace affresco::data
