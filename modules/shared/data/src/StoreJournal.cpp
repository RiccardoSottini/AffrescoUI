/// @file
/// data::Store: the journal of writes, undo and redo, and the archive (Store.hpp).

#include "StoreImpl.hpp"

#include <cstdint>
#include <format>
#include <ranges>
#include <set>
#include <utility>

namespace affresco::data {

namespace {

/// Parses a column holding a JSON object, or null.
/// @param statement The statement on a row.
/// @param column The column.
/// @return The value.
/// @throws DataError "io" if it holds anything else.
json jsonColumn(const sql::Statement& statement, int column) {
	return statement.isNull(column) ? json() : storedObject(statement.textView(column));
}

/// One journal entry of the current row of a statement over the journal.
/// @param read The statement: seq, grp, time, author, action, collection, id, before, after, state.
/// @return The entry.
JournalEntry entryOf(const sql::Statement& read) {
	return {read.integer(0), read.integer(1), read.integer(2),     read.text(3),        read.text(4),
	        read.text(5),    read.text(6),    jsonColumn(read, 7), jsonColumn(read, 8), read.integer(9) == 1};
}

/// The entries of a group, with their record's sequence and model version.
struct GroupEntry {
	JournalEntry entry;        ///< The entry.
	std::int64_t sequence = 0; ///< The record's sequence.
	int version = 0;           ///< The model version it was written at.
};

/// Reads a group's entries, in journal order.
/// @param impl The store.
/// @param group The group.
/// @return They.
std::vector<GroupEntry> groupEntries(Store::Impl& impl, std::int64_t group) {
	const Prepared read(impl, "SELECT seq, grp, time, author, action, collection, id, before, after, state, recordSeq, "
	                          "version FROM journal WHERE grp = ?1 ORDER BY seq");
	read->bind(1, group);
	std::vector<GroupEntry> entries;
	while(read->step()) entries.push_back({entryOf(*read), read->integer(10), static_cast<int>(read->integer(11))});
	return entries;
}

/// A group undo or redo looks at.
struct NextGroup {
	std::int64_t group = 0; ///< The group.
	std::int64_t state = 0; ///< Its JournalState.
};

/// Which group to look for.
enum class Which : std::uint8_t {
	Undo,     ///< The newest done here.
	Redo,     ///< The oldest undone one.
	Elsewhere ///< The newest another device did.
};

/// The group undo would undo, redo redo, or undoElsewhere() take back.
/// @param impl The store.
/// @param which Which.
/// @return It, or std::nullopt.
std::optional<NextGroup> nextGroup(Store::Impl& impl, Which which) {
	const char* const query =
	    which == Which::Undo   ? "SELECT grp, state FROM journal WHERE state = 0 OR state = 3 ORDER BY grp DESC LIMIT 1"
		: which == Which::Redo ? "SELECT grp, state FROM journal WHERE state = 1 ORDER BY grp LIMIT 1"
		                       : "SELECT grp, state FROM journal WHERE state = 4 ORDER BY grp DESC LIMIT 1";
	const Prepared read(impl, query);
	if(!read->step()) return std::nullopt;
	return NextGroup{read->integer(0), read->integer(1)};
}

/// Sets the state of a group.
/// @param impl The store.
/// @param group The group.
/// @param state The JournalState.
void markGroup(Store::Impl& impl, std::int64_t group, std::int64_t state) {
	const Prepared mark(impl, "UPDATE journal SET state = ?1 WHERE grp = ?2");
	mark->bind(1, state).bind(2, group).run();
}

/// Has records put back fit those written since: another device's group isn't always the last thing done.
/// @param impl The store; what throws rolls its transaction back.
/// @param entries The group's.
/// @param touched Gets the collections written besides.
/// @throws DataError If one is referred to by a record that needs it, or refers to one that is gone, or takes a value
/// that must be unique.
void checkBack(Store::Impl& impl, const std::vector<GroupEntry>& entries, std::set<std::string>& touched) {
	for(const GroupEntry& it : entries) {
		const JournalEntry& entry = it.entry;
		const std::optional<Row> row = impl.row(entry.collection, entry.id);
		if(!row) {
			impl.releaseReferences(entry.collection, entry.id, "app", touched);
			continue;
		}
		const Model& model = impl.modelOf(entry.collection, entry.collection);
		impl.checkLinks(model, Store::Impl::recordOf(model, *row).fields, entry.id, entry.collection);
	}
}

/// Puts the records of a group back as they were before it.
/// @param impl The store.
/// @param group The group.
/// @param state Its JournalState after.
/// @return The collections written.
std::set<std::string> takeBack(Store::Impl& impl, std::int64_t group, std::int64_t state) {
	const std::vector<GroupEntry> entries = groupEntries(impl, group);
	std::set<std::string> touched;
	sql::Transaction transaction(impl.db, sql::Holds::Records);
	for(const GroupEntry& it : std::views::reverse(entries)) {
		const JournalEntry& entry = it.entry;
		const auto model = impl.models.find(entry.collection);
		if(model == impl.models.end() || model->second.version != it.version)
			throw DataError("model", entry.collection + ": its model changed since this write: it can't be undone");
		if(entry.action == "insert") impl.deleteRow(entry.collection, entry.id);
		else if(entry.action == "delete") {
			Row row = rowFrom(entry.before, it.sequence);
			impl.insertRow(entry.collection, row);
		} else {
			impl.writeBody(entry.collection, rowFrom(entry.before, it.sequence));
		}
		touched.insert(entry.collection);
	}
	if(state == JournalState::Settled) checkBack(impl, entries, touched);
	markGroup(impl, group, state);
	transaction.commit();
	return touched;
}

/// Whether the records of a group are as it left them.
/// @param impl The store.
/// @param group The group.
/// @return It.
bool asLeft(Store::Impl& impl, std::int64_t group) {
	std::set<std::pair<std::string, std::string>> seen;
	for(const GroupEntry& it : std::views::reverse(groupEntries(impl, group))) { // each record's last write
		if(!seen.insert({it.entry.collection, it.entry.id}).second || !impl.models.contains(it.entry.collection))
			continue;
		const std::optional<Row> row = impl.row(it.entry.collection, it.entry.id);
		if((row ? rowJson(*row) : json()) != it.entry.after) return false;
	}
	return true;
}

} // namespace

void Store::Impl::journal(const std::string& author, const char* action, const std::string& collection,
                          const std::string& id, std::int64_t sequence, const json& before, const json& after) {
	std::int64_t entryGroup = batches > 0 ? group : 0;
	if(entryGroup == 0) { // a group of its own, or the batch's first write
		const Prepared last(*this, "SELECT COALESCE(MAX(grp), 0) + 1 FROM journal");
		entryGroup = last->step() ? last->integer(0) : 1;
		last->reset();
		if(batches > 0) group = entryGroup;
		if(!elsewhere) // a new write: what redo held is gone
			Prepared(*this, "UPDATE journal SET state = 2 WHERE state = 1")->run();
	}
	if(elsewhere) changedElsewhere(collection, id);
	const Prepared write(*this, "INSERT INTO journal(grp, time, author, action, collection, id, recordSeq, version, "
	                            "before, after, state) VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11)");
	const auto model = models.find(collection);
	write->bind(1, entryGroup).bind(2, clock()).bind(3, author).bind(4, std::string_view(action)).bind(5, collection);
	write->bind(6, id).bind(7, sequence).bind(8, std::int64_t{model == models.end() ? 0 : model->second.version});
	if(before.is_null()) write->bindNull(9);
	else write->bind(9, before.dump());
	if(after.is_null()) write->bindNull(10);
	else write->bind(10, after.dump());
	write->bind(11, elsewhere ? JournalState::Elsewhere : JournalState::Done).run();
	if(untrimmed++ % trimEvery == 0) trim();
}

// Bounded, the oldest first. Another device's have a bound of their own, so that however much one writes, what was done
// here can still be undone; its groups go whole.
void Store::Impl::trim() {
	const Prepared own(*this,
	                   "DELETE FROM journal WHERE state != 4 AND seq <= (SELECT seq FROM journal WHERE state != 4 "
	                   "ORDER BY seq DESC LIMIT 1 OFFSET ?1)");
	own->bind(1, static_cast<std::int64_t>(Limits::journalEntries)).run();
	const Prepared others(*this,
	                      "DELETE FROM journal WHERE state = 4 AND grp < (SELECT grp FROM journal WHERE state = 4 "
	                      "ORDER BY seq DESC LIMIT 1 OFFSET ?1)");
	others->bind(1, static_cast<std::int64_t>(Limits::journalElsewhere)).run();
}

void Store::Impl::changedElsewhere(const std::string& collection, const std::string& id) {
	const Prepared mark(*this, "UPDATE journal SET state = CASE state WHEN 0 THEN 3 ELSE 2 END WHERE state < 2 AND "
	                           "grp IN (SELECT grp FROM journal WHERE collection = ?1 AND id = ?2 AND state < 2)");
	mark->bind(1, collection).bind(2, id).run();
}

Store::Batch::Batch(Store& store) : store_(store), outermost_(store.impl_->batches == 0) {
	++store_.impl_->batches;
	if(outermost_) store_.impl_->group = 0; // the first write takes a new group
}

Store::Batch::~Batch() {
	if(--store_.impl_->batches == 0) store_.impl_->group = 0;
}

bool Store::canUndo() const { return nextGroup(*impl_, Which::Undo).has_value(); }

bool Store::canRedo() const { return nextGroup(*impl_, Which::Redo).has_value(); }

bool Store::undo() {
	Impl& impl = *impl_;
	const std::optional<NextGroup> next = nextGroup(impl, Which::Undo);
	if(!next) return false;
	if(next->state == JournalState::ChangedElsewhere) {
		markGroup(impl, next->group, JournalState::Settled);
		throw DataError("changed", "what was done last here was changed on another device since, so it stays");
	}
	for(const std::string& collection : takeBack(impl, next->group, JournalState::Undone)) notify(collection);
	return true;
}

bool Store::canUndoElsewhere() const { return nextGroup(*impl_, Which::Elsewhere).has_value(); }

bool Store::undoElsewhere() {
	Impl& impl = *impl_;
	const std::optional<NextGroup> next = nextGroup(impl, Which::Elsewhere);
	if(!next) return false;
	std::set<std::string> touched;
	try {
		if(!asLeft(impl, next->group)) throw DataError("changed", "");
		touched = takeBack(impl, next->group, JournalState::Settled);
	} catch(const DataError&) { // what was done here since needs it: the next call goes to the one before
		markGroup(impl, next->group, JournalState::Settled);
		throw DataError("changed", "what another device did last was changed since, so it stays");
	}
	for(const std::string& collection : touched) notify(collection);
	return true;
}

bool Store::redo() {
	Impl& impl = *impl_;
	const std::optional<NextGroup> next = nextGroup(impl, Which::Redo);
	if(!next) return false;
	const std::vector<GroupEntry> entries = groupEntries(impl, next->group);
	std::set<std::string> touched;
	sql::Transaction transaction(impl.db, sql::Holds::Records);
	for(const GroupEntry& it : entries) {
		const JournalEntry& entry = it.entry;
		const auto model = impl.models.find(entry.collection);
		if(model == impl.models.end() || model->second.version != it.version)
			throw DataError("model", entry.collection + ": its model changed since this write: it can't be redone");
		if(entry.action == "delete") impl.deleteRow(entry.collection, entry.id);
		else if(entry.action == "insert") {
			Row row = rowFrom(entry.after, it.sequence);
			impl.insertRow(entry.collection, row);
		} else {
			impl.writeBody(entry.collection, rowFrom(entry.after, it.sequence));
		}
		touched.insert(entry.collection);
	}
	markGroup(impl, next->group, JournalState::Done);
	transaction.commit();
	for(const std::string& collection : touched) notify(collection);
	return true;
}

std::vector<JournalEntry> Store::journal(std::size_t limit, const std::string& collection) const {
	const Prepared read(*impl_,
	                    "SELECT seq, grp, time, author, action, collection, id, before, after, state FROM journal "
	                    "WHERE (?1 = '' OR collection = ?1) ORDER BY seq DESC LIMIT ?2");
	read->bind(1, collection).bind(2, static_cast<std::int64_t>(std::min<std::size_t>(limit, Limits::journalEntries)));
	std::vector<JournalEntry> entries;
	while(read->step()) entries.push_back(entryOf(*read));
	return entries;
}

std::vector<ArchivedRecord> Store::archived(const std::string& collection, std::size_t limit) const {
	sql::Statement read(impl_->db, "SELECT migration, id, created, updated, body, reason FROM archive WHERE "
	                               "collection = ?1 ORDER BY seq DESC LIMIT ?2");
	read.bind(1, collection).bind(2, static_cast<std::int64_t>(std::min<std::size_t>(limit, Limits::queryResults)));
	std::vector<ArchivedRecord> records;
	while(read.step())
		records.push_back({read.integer(0),
		                   {read.text(1), read.integer(2), read.integer(3), storedObject(read.textView(4))},
		                   read.text(5)});
	return records;
}

Record Store::restoreArchived(const std::string& collection, std::int64_t migration, const std::string& id,
                              const std::string& author) {
	sql::Statement read(impl_->db, "SELECT body FROM archive WHERE collection = ?1 AND migration = ?2 AND id = ?3");
	read.bind(1, collection).bind(2, migration).bind(3, id);
	if(!read.step())
		throw DataError("notFound",
		                std::format("{}: no record '{}' archived by migration {}", collection, id, migration));
	json fields = storedObject(read.textView(0));
	read.reset();
	const Model& model = impl_->modelOf(collection, collection);
	json declared = json::object();
	for(const std::string& name : model.order)
		if(fields.contains(name)) declared[name] = fields[name];
	if(!impl_->row(collection, id)) declared["id"] = id;
	return insert(collection, declared, author);
}

} // namespace affresco::data
