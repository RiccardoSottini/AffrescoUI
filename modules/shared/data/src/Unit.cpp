/// @file
/// data::Unit (Unit.hpp): a transaction over several writes, the notes of what ran and the messages left for others.

#include "Units.hpp"

#include <algorithm>
#include <map>
#include <ranges>
#include <set>

namespace affresco::data {

namespace {

/// The version kept in the database. @param impl The store. @return It.
std::int64_t keptVersion(Store::Impl& impl) {
	const Prepared read(impl, "SELECT CAST(value AS BIGINT) FROM meta WHERE key = 'version'");
	return read->step() ? read->integer(0) : 0;
}

/// A run of the current row of a statement over runs. @param read Its columns: version, time, grp, viewer, key, undo,
/// note. @return The run.
RunNote runAt(const sql::Statement& read) {
	const json note = storedObject(read.textView(6));
	RunNote run;
	run.version = static_cast<std::uint64_t>(read.integer(0));
	run.time = read.integer(1);
	run.group = read.integer(2);
	run.viewer = read.text(3);
	run.key = read.text(4);
	run.undo = read.text(5);
	run.command = note.value("command", "");
	run.agent = note.value("agent", "");
	run.commit = note.value("commit", "");
	run.trace = note.value("trace", "");
	run.result = note.value("result", json());
	run.chain = note.value("chain", json());
	return run;
}

/// What a group wrote to one record, its writes joined.
struct GroupWrite {
	json before;               ///< The record before the group, or null.
	json after;                ///< It after, or null.
	std::int64_t sequence = 0; ///< Its sequence.
	std::int64_t version = 0;  ///< The model's version then.
};

/// By collection and id, in no order that matters: each record is put back by itself.
using GroupWrites = std::map<std::pair<std::string, std::string>, GroupWrite>;

/// Reads what a group wrote. @param impl The store. @param group The group. @return It.
GroupWrites writesOf(Store::Impl& impl, std::int64_t group) {
	const Prepared read(impl, "SELECT collection, id, before, after, recordSeq, version FROM journal WHERE grp = ?1 "
	                          "ORDER BY seq");
	read->bind(1, group);
	GroupWrites writes;
	while(read->step()) {
		const auto [write, first] = writes.try_emplace({read->text(0), read->text(1)});
		if(first) write->second.before = read->isNull(2) ? json() : storedObject(read->textView(2));
		write->second.after = read->isNull(3) ? json() : storedObject(read->textView(3));
		write->second.sequence = read->integer(4);
		write->second.version = read->integer(5);
	}
	return writes;
}

/// Fails as a unit that can't be taken back does.
[[noreturn]] void changedSince() { throw DataError("changed", "what it wrote was changed since, so it stays"); }

/// Checks that a record is as a group left it. @param impl The store. @param at The record. @param write What the
/// group wrote. @throws DataError "changed" if it isn't.
void expectAsLeft(Store::Impl& impl, const std::pair<std::string, std::string>& at, const GroupWrite& write) {
	const auto model = impl.models.find(at.first);
	if(model == impl.models.end() || model->second.version != write.version) changedSince();
	const std::optional<Row> row = impl.row(at.first, at.second);
	if((row ? rowJson(*row) : json()) != write.after) changedSince();
}

/// Puts a record back as it was before a group. @param impl The store. @param at The record. @param write What the
/// group wrote. @param author Who does.
void putBack(Store::Impl& impl, const std::pair<std::string, std::string>& at, const GroupWrite& write,
             const std::string& author) {
	const auto& [collection, id] = at;
	if(write.before.is_null() && write.after.is_null()) return; // made and deleted within the group
	if(write.before.is_null()) {
		impl.deleteRow(collection, id);
		impl.journal(author, "delete", collection, id, write.sequence, write.after, nullptr);
		return;
	}
	Row row = rowFrom(write.before, write.sequence);
	if(write.after.is_null()) impl.insertRow(collection, row);
	else {
		row.updated = impl.clock();
		impl.writeBody(collection, row);
	}
	impl.journal(author, write.after.is_null() ? "insert" : "update", collection, id, row.sequence, write.after,
	             rowJson(row));
}

} // namespace

/// An open unit's transaction and batch, ended in the opposite order.
struct Unit::State {
	Store& store;                 ///< The store.
	Store::Batch batch;           ///< Its writes are one group.
	sql::Transaction transaction; ///< Rolled back if it isn't committed.

	/// Opens it. @param opened The store. @param impl Its implementation.
	State(Store& opened, Store::Impl& impl) : store(opened), batch(opened), transaction(impl.db, sql::Holds::Records) {
		// In SQLite the first statement writes, so that another process's unit waits here, and not after this one has
		// read. Another database holds the records from the start
		if(!impl.db.engine()) Prepared(impl, "UPDATE meta SET value = value WHERE key = 'version'")->run();
		impl.holding = true;
	}
	~State() {
		Store::Impl& impl = UnitAccess::of(store);
		impl.holding = false;
	}
	State(const State&) = delete;
	State& operator=(const State&) = delete;
	State(State&&) = delete;
	State& operator=(State&&) = delete;
};

Unit::Unit(Store& store) : store_(store) {
	Store::Impl& impl = UnitAccess::of(store);
	if(impl.holding) throw DataError("io", "data: a unit is open already");
	state_ = std::make_unique<State>(store, impl);
	impl.catchUp();
}

Unit::~Unit() {
	if(!state_) return;
	state_.reset();
	UnitAccess::of(store_).held.clear();
}

std::vector<std::pair<std::string, std::string>> Unit::takeBack(const RunNote& run, const std::string& author) {
	Store::Impl& impl = UnitAccess::of(store_);
	const GroupWrites writes = writesOf(impl, run.group);
	if(run.group != 0 && writes.empty()) changedSince(); // the journal no longer has it
	for(const auto& [at, write] : writes) expectAsLeft(impl, at, write);
	std::vector<std::pair<std::string, std::string>> written;
	for(const auto& [at, write] : writes) {
		putBack(impl, at, write, author);
		impl.held.insert(at.first);
		written.push_back(at);
	}
	impl.changes += written.empty() ? 0U : 1U;
	return written;
}

std::uint64_t Unit::commit(RunNote run, const std::vector<Message>& messages) {
	Store::Impl& impl = UnitAccess::of(store_);
	const std::int64_t version = keptVersion(impl) + 1;
	json note = {{"command", run.command}, {"agent", run.agent},   {"commit", run.commit},
	             {"trace", run.trace},     {"result", run.result}, {"messages", messages.size()}};
	if(!run.chain.is_null()) note["chain"] = run.chain;
	const Prepared keep(impl, "INSERT INTO runs(version, time, grp, viewer, key, undo, note) VALUES(?1, ?2, ?3, ?4, "
	                          "?5, ?6, ?7)");
	keep->bind(1, version).bind(2, impl.clock()).bind(3, impl.group).bind(4, run.viewer).bind(5, run.key);
	keep->bind(6, run.undo).bind(7, note.dump()).run();
	std::size_t part = 0;
	for(Message message : messages) {
		message.version = static_cast<std::uint64_t>(version);
		if(message.kind == "topic") message.part = part++;
		leaveMessage(impl, message);
	}
	Prepared(impl, "UPDATE meta SET value = CAST(value AS BIGINT) + 1 WHERE key = 'version'")->run();
	const Prepared trim(impl, "DELETE FROM runs WHERE version <= ?1"); // as many as the journal keeps entries
	trim->bind(1, version - static_cast<std::int64_t>(Limits::journalEntries)).run();
	state_->transaction.commit();
	state_.reset();
	if(impl.db.engine()) impl.ownUnits.push_back(static_cast<std::uint64_t>(version));
	if(impl.ownUnits.size() > Store::Impl::maxOwn) impl.ownUnits.pop_front();
	UnitAccess::tell(store_);
	return static_cast<std::uint64_t>(version);
}

std::uint64_t versionOf(Store& store) { return static_cast<std::uint64_t>(keptVersion(UnitAccess::of(store))); }

std::optional<RunNote> runWithKey(Store& store, const std::string& viewer, const std::string& key) {
	if(key.empty()) return std::nullopt;
	const Prepared read(UnitAccess::of(store), "SELECT version, time, grp, viewer, key, undo, note FROM runs WHERE "
	                                           "viewer = ?1 AND key = ?2 AND key != ''");
	read->bind(1, viewer).bind(2, key);
	if(!read->step()) return std::nullopt;
	return runAt(*read);
}

std::optional<RunNote> runWithUndo(Store& store, const std::string& token) {
	if(token.empty()) return std::nullopt;
	const Prepared read(UnitAccess::of(store), "SELECT version, time, grp, viewer, key, undo, note FROM runs WHERE "
	                                           "undo = ?1 AND undo != ''");
	read->bind(1, token);
	if(!read->step()) return std::nullopt;
	return runAt(*read);
}

std::vector<RunNote> runs(Store& store, std::size_t limit) {
	const Prepared read(UnitAccess::of(store),
	                    "SELECT version, time, grp, viewer, key, undo, note FROM runs ORDER BY version DESC LIMIT ?1");
	read->bind(1, static_cast<std::int64_t>(std::min(limit, Limits::queryResults)));
	std::vector<RunNote> found;
	while(read->step()) found.push_back(runAt(*read));
	return found;
}

} // namespace affresco::data
