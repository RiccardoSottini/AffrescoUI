#pragma once

/// @file
/// data::Store: an app's records, kept apart from its document in a SQLite database of their own
/// (`<data dir>/<screen name>.data.sqlite`, WAL mode), each write checked against the models, journaled with undo
/// and redo, and every model change applied as an atomic, archived migration.

#include "affresco/core/Signal.hpp"
#include "affresco/data/Engine.hpp"
#include "affresco/data/Migration.hpp"
#include "affresco/data/Model.hpp"
#include "affresco/data/Query.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace affresco::data {

/// A stored record.
struct Record {
	std::string id;           ///< Its stable id.
	std::int64_t created = 0; ///< When it was stored (ms since 1970, UTC).
	std::int64_t updated = 0; ///< When it last changed.
	json fields;              ///< Its fields the model declares.

	/// The record as screens read it: `{"id", "created", "updated", ...fields}`.
	/// @return The object.
	[[nodiscard]] json toJson() const;
};

/// A record with its place in the order records were stored in, as another store of the same app holds it
/// (Store::replicate()).
struct PlacedRecord {
	std::int64_t sequence = 0; ///< Its place: greater for a record stored later.
	Record record;             ///< The record.
};

/// A record written, by its collection and id (Store::writtenSince()).
struct WrittenRecord {
	std::string collection; ///< The collection.
	std::string id;         ///< The record: read it again to know whether it was stored, changed or deleted.
	bool made = false;      ///< Whether the first of these writes stored it: it wasn't there before.
};

/// A record as another device of the app left it (Store::take()).
struct SentRecord {
	std::string collection;     ///< The collection.
	std::string id;             ///< The record.
	std::optional<json> fields; ///< All its fields; std::nullopt if it was deleted.
};

/// How Store::refresh() changed a query's results.
///
/// Followed record by record, it lists places: `replaced` and `inserted` in the results after, `removed` in the results
/// before, each in ascending order; taking out the removed, putting in the inserted, then the replaced, from the
/// results after, turns the results before into them. Read whole (`whole`), it lists none and says only whether they
/// differ.
struct ResultChange {
	bool whole = false;                ///< The query was read whole.
	bool differs = false;              ///< Read whole: the results differ from those before.
	std::vector<std::size_t> replaced; ///< Records that changed in place (places after).
	std::vector<std::size_t> removed;  ///< Records taken out (places before).
	std::vector<std::size_t> inserted; ///< Records put in (places after).

	/// Whether the results are as they were.
	/// @return true if nothing changed.
	[[nodiscard]] bool empty() const noexcept;
};

/// One entry of the journal: a write, who made it and when, and the record before and after.
struct JournalEntry {
	std::int64_t sequence = 0; ///< Its place in the journal.
	std::int64_t group = 0;    ///< The writes undone and redone together (one event's, a Batch's).
	std::int64_t time = 0;     ///< When (ms since 1970, UTC).
	std::string author;        ///< Who: the person ("app"), an agent's name, "seed", "import".
	std::string action;        ///< "insert", "update" or "delete".
	std::string collection;    ///< The collection.
	std::string id;            ///< The record.
	json before;               ///< The record before (null for an insert).
	json after;                ///< The record after (null for a delete).
	bool undone = false;       ///< Whether it is undone (redo brings it back).

	/// As JSON.
	/// @return `{"sequence", "group", "time", "author", "action", "collection", "id", "before", "after", "undone"}`.
	[[nodiscard]] json toJson() const;
};

/// What following a version of the models did, or would do, to one collection.
struct CollectionReport {
	std::string collection;            ///< The collection.
	std::string action;                ///< "create", "migrate", "revert", "check" or "none".
	int from = 0;                      ///< The version stored before.
	int to = 0;                        ///< The version after.
	std::size_t records = 0;           ///< Records looked at.
	std::size_t changed = 0;           ///< Records changed.
	std::size_t failed = 0;            ///< Records that don't fit (the change is refused if any).
	std::size_t archived = 0;          ///< Records whose former values were archived.
	std::size_t seeded = 0;            ///< Records a new collection started with (seed or import).
	bool destructive = false;          ///< It drops values (archived).
	bool restoredArchive = false;      ///< A revert put the archived records back instead of running an inverse.
	std::vector<std::string> failures; ///< The first failures: "id 17: duration: expected an integer".
};

/// What following a version of the models did, or would do.
struct FollowReport {
	std::vector<CollectionReport> collections; ///< The collections that change.

	/// Whether every record fits.
	/// @return true if none failed.
	[[nodiscard]] bool ok() const noexcept;
	/// Records changed in all.
	/// @return The count.
	[[nodiscard]] std::size_t changed() const noexcept;
	/// One line for a reviewer: "songs: 312 records migrate (3 to 4), 3 fail: id 17: ...".
	/// @return The text; "" if nothing changes.
	[[nodiscard]] std::string text() const;
	/// As JSON: `[{"collection", "action", "from", "to", "records", "changed", "failed", ...}]`.
	/// @return The list.
	[[nodiscard]] json toJson() const;
};

/// A record archived by a migration: its fields before it, restorable.
struct ArchivedRecord {
	std::int64_t migration = 0; ///< The migration that archived it.
	Record record;              ///< The record as it was.
	std::string reason;         ///< "migrate" (values changed or dropped) or "revert" (didn't fit the older model).
};

/// A screen's records: collections of typed records in one SQLite database, apart from the document.
///
/// The store follows the document's "models" (follow()): it creates collections (seeded once), migrates their
/// records when a model's version rises, and undoes a migration when it falls, all atomically. Every write is
/// validated against the model, so a bad record never gets in, and journaled. A field the models no longer declare
/// keeps its values in the records, unread, so a view or model edit never erases what was stored.
/// Invariants: one thread (the main thread); every SQL text is a constant of this module, values are bound.
class Store {
public:
	/// Opens a store.
	/// @param file The database file (created if missing, WAL mode); empty for an in-memory store.
	/// @throws DataError "io" if it can't be opened.
	explicit Store(std::filesystem::path file = {});
	/// Opens a store kept in another database, which other processes may be using too: a server's (its units,
	/// Unit.hpp). What only SQLite has, a copy() and what a second device of an app sends, is refused.
	/// @param engine Its connection, which is this store's alone.
	/// @return It.
	/// @throws DataError "io" if its tables can't be made.
	[[nodiscard]] static Store over(std::shared_ptr<sql::Engine> engine);
	~Store();
	Store(const Store&) = delete;
	Store& operator=(const Store&) = delete;
	Store(Store&&) = delete;
	Store& operator=(Store&&) = delete;

	/// Where the database is.
	/// @return The file, or empty for an in-memory store.
	[[nodiscard]] const std::filesystem::path& file() const noexcept;

	/// Sets how migration and import expressions are evaluated (format::evaluateExpression).
	/// @param evaluate The evaluator.
	void setEvaluator(Evaluator evaluate);

	/// Sets the clock records' times come from (the system's by default).
	/// @param clock Gives ms since 1970, UTC.
	void setClock(std::function<std::int64_t()> clock);

	/// Sets what the ids the store makes start with, so that two stores of one app, on two devices, never make the
	/// same one: "k7f2-" gives "k7f2-1", "k7f2-2"... ("1", "2"... by default).
	/// @param prefix Letters, digits, "-" and "_", at most 32 of them; a prefix that isn't is ignored.
	void setIdPrefix(const std::string& prefix);

	/// The models followed last.
	/// @return They.
	[[nodiscard]] const Models& models() const noexcept;

	/* Following the document's models */

	/// Brings the store to a version of the models: creates new collections (with their seed, or their
	/// importFrom records from @p oldState), migrates or reverts the collections whose version changed, and checks
	/// every record against changed models. All at once, or nothing.
	/// @param section The document's "models" section (null: none).
	/// @param author Who changed the models, for the journal and the migrations.
	/// @param oldState A state an earlier version of the app kept on disk, for importFrom (nullptr: none).
	/// @return What it did.
	/// @throws DocumentError If the section is malformed; DataError "migration" naming the records that don't fit.
	FollowReport follow(const json& section, const std::string& author, const json* oldState = nullptr);

	/// What follow() would do, on a copy of the store: nothing here changes.
	/// @param section The models.
	/// @param oldState As for follow().
	/// @return The report; ok() is false if records don't fit.
	/// @throws DocumentError If the section is malformed.
	[[nodiscard]] FollowReport plan(const json& section, const json* oldState = nullptr) const;

	/// A copy of the store in memory (records, journal, archive and models), for example for a preview to change.
	/// @return The copy, with the same evaluator and clock.
	[[nodiscard]] std::unique_ptr<Store> copy() const;

	/// Keeps a value beside the records, which isn't one of them: a note of the store's owner about them.
	/// @param name Its name.
	/// @param value It; null forgets it.
	/// @throws DataError "io" on failure.
	void keep(std::string_view name, const json& value);
	/// A value keep() kept.
	/// @param name Its name.
	/// @return It, or null.
	/// @throws DataError "io" on failure.
	[[nodiscard]] json kept(std::string_view name) const;

	/// Whether a version of the models differs from the one followed last.
	/// @param section The models.
	/// @return true if it does.
	[[nodiscard]] bool differs(const json& section) const;

	/* Records */

	/// Stores a new record.
	/// @param collection The collection.
	/// @param fields Its fields; a given "id" is kept if it is free.
	/// @param author Who.
	/// @return The record stored.
	/// @throws DataError "model", "invalid", "unique", "reference" or "limit"; nothing changes then.
	Record insert(const std::string& collection, const json& fields, const std::string& author);
	/// Changes some fields of a record (a null removes an optional field).
	/// @param collection The collection.
	/// @param id The record.
	/// @param changes The fields to change.
	/// @param author Who.
	/// @return The record after.
	/// @throws DataError "notFound" and as insert().
	Record update(const std::string& collection, const std::string& id, const json& changes, const std::string& author);
	/// Deletes a record. References to it are refused or nullified, as their fields say.
	/// @param collection The collection.
	/// @param id The record.
	/// @param author Who.
	/// @throws DataError "notFound" or "reference".
	void remove(const std::string& collection, const std::string& id, const std::string& author);
	/// Reads a record.
	/// @param collection The collection.
	/// @param id The record.
	/// @return It, or std::nullopt.
	[[nodiscard]] std::optional<Record> get(const std::string& collection, const std::string& id) const;
	/// Reads the records a query selects.
	/// @param query The query.
	/// @return Them, at most query.limit.
	/// @throws DataError "model" if its collection isn't one.
	[[nodiscard]] std::vector<Record> query(const Query& query) const;
	/// Counts the records a query selects (its limit and offset aside).
	/// @param query The query.
	/// @return The count.
	[[nodiscard]] std::size_t count(const Query& query) const;
	/// Runs a query written as JSON (Query.hpp): its records as JSON, or its count.
	/// @param query The query.
	/// @param where Its place, for errors.
	/// @return A list of records, or a number for a count.
	/// @throws DataError If it is malformed.
	[[nodiscard]] json run(const json& query, const std::string& where) const;
	/// Brings a query's results up to date: what run() reads now, from what it read at an earlier change,
	/// following the records written since one by one when it can (a field changed in place, a record that left the
	/// results or came in at their end), else reading the query whole.
	///
	/// Verify mode (AFFRESCOUI_VERIFY_UPDATES=1 as the store is made) reads every refresh whole too and refuses a
	/// difference.
	/// @param query The query, as run() takes it.
	/// @param results What run() gave for it when changes() was `since`; brought up to date (unchanged on a throw).
	/// @param since That change.
	/// @param where Its place, for errors.
	/// @return How the results changed.
	/// @throws DataError As run(); "check" in verify mode if the results followed differ from a full read.
	ResultChange refresh(const json& query, json& results, std::uint64_t since, const std::string& where) const;
	/// The number of records of a collection.
	/// @param collection The collection.
	/// @return The count.
	[[nodiscard]] std::size_t size(const std::string& collection) const;

	/* A second store of the same app: another device it is open on */

	/// The records written since a change: stored, changed, deleted, put back by undo and redo, or changed as the
	/// models did.
	/// @param since What changes() was.
	/// @return Each once, the latest first; std::nullopt if they can't be told one by one (too many since): any record
	///         may differ then.
	[[nodiscard]] std::optional<std::vector<WrittenRecord>> writtenSince(std::uint64_t since) const;
	/// A record with its place.
	/// @param collection The collection.
	/// @param id The record.
	/// @return It, or std::nullopt.
	[[nodiscard]] std::optional<PlacedRecord> placed(const std::string& collection, const std::string& id) const;
	/// A collection's records with their places, in the order they were stored, a part at a time.
	/// @param collection The collection.
	/// @param after Only those stored after this place (0: from the first).
	/// @param count At most this many.
	/// @return They; empty if the store has no such collection, or no more of them.
	[[nodiscard]] std::vector<PlacedRecord> placedAfter(const std::string& collection, std::int64_t after,
	                                                    std::size_t count) const;
	/// Makes a collection's records those another store of the app holds, with their ids, times and places. What
	/// comes this way isn't a write of this store's: it isn't journaled, so undo never takes it back, and references
	/// and unique fields are the other store's to check. A record of this store's own that is in the way of a place
	/// moves to the end. A write of this store's to a record that differs after is one undo() no longer takes back.
	/// All at once, or nothing.
	/// @param collection The collection.
	/// @param records The records to store or replace.
	/// @param gone The ids to delete (those not here are skipped).
	/// @param whole Whether the collection holds only `records`, and `kept`, after: every other one goes.
	/// @param kept Ids that stay as they are here, when `whole`.
	/// @throws DataError "model" if there is no such collection, "invalid" if a record doesn't fit its model, "limit".
	void replicate(const std::string& collection, const std::vector<PlacedRecord>& records,
	               const std::vector<std::string>& gone = {}, bool whole = false,
	               const std::vector<std::string>& kept = {});
	/// Takes what another device wrote, checked against the models and journaled as any write. All or nothing, in
	/// any order: references and unique fields are checked once everything is in. It is that device's to undo: undo()
	/// here never takes it back, nor a write of this store's to one of these records before it; undoElsewhere() does.
	/// @param records The records, each once.
	/// @param author Who.
	/// @throws DataError As insert(), update() and remove(); nothing changes then.
	void take(const std::vector<SentRecord>& records, const std::string& author);

	/* The journal */

	/// Groups the writes made while it lives into one step of undo and redo.
	class Batch {
	public:
		/// Starts grouping (nested batches join the outermost).
		/// @param store The store; outlives the batch.
		explicit Batch(Store& store);
		~Batch();
		Batch(const Batch&) = delete;
		Batch& operator=(const Batch&) = delete;
		Batch(Batch&&) = delete;
		Batch& operator=(Batch&&) = delete;

	private:
		Store& store_;   ///< The store.
		bool outermost_; ///< Whether this one started the group.
	};

	/// Whether there is a write of this store's to undo.
	/// @return true if there is.
	[[nodiscard]] bool canUndo() const;
	/// Whether there is an undone write to redo.
	/// @return true if there is.
	[[nodiscard]] bool canRedo() const;
	/// Undoes the last group of writes made in this store: never another device's (take(), replicate()).
	/// @return Whether there was one.
	/// @throws DataError "model" if the collection's model changed since (undo stops at a migration); "changed" if
	/// another device changed one of its records since: the group stays done, and the next undo goes to the one before.
	bool undo();
	/// Whether another device wrote something undoElsewhere() would take back.
	/// @return true if it did.
	[[nodiscard]] bool canUndoElsewhere() const;
	/// Takes back the last group of writes another device made (take()), apart from undo(): the person here decides on
	/// what a device did to their records. It isn't redone.
	/// @return Whether there was one.
	/// @throws DataError "changed" if one of its records was changed since, or is needed by one that was: the group
	/// stays, and the next call goes to the one before.
	bool undoElsewhere();
	/// Redoes the last undone group.
	/// @return Whether there was one.
	/// @throws DataError As undo().
	bool redo();
	/// The journal, newest first.
	/// @param limit At most this many entries.
	/// @param collection Only this collection's ("" for all).
	/// @return The entries.
	[[nodiscard]] std::vector<JournalEntry> journal(std::size_t limit, const std::string& collection = "") const;

	/* The archive */

	/// The records a collection's migrations archived, newest first.
	/// @param collection The collection.
	/// @param limit At most this many.
	/// @return They.
	[[nodiscard]] std::vector<ArchivedRecord> archived(const std::string& collection, std::size_t limit = 1000) const;
	/// Puts an archived record back as a new record of its collection, checked against the model now.
	/// @param collection The collection.
	/// @param migration The migration that archived it.
	/// @param id Its id.
	/// @param author Who.
	/// @return The record stored (a new id if its own is taken).
	/// @throws DataError "notFound", or as insert() if it doesn't fit the model now.
	Record restoreArchived(const std::string& collection, std::int64_t migration, const std::string& id,
	                       const std::string& author);

	/// What agents see of the store: each collection's model version, its fields' types and its count of
	/// records, never a record.
	/// @return `{"songs": {"version": 3, "count": 312, "fields": {...}}}`.
	[[nodiscard]] json outline() const;

	Signal<const std::string&> onChange; ///< A collection's records changed (its name).

	/// Counts the store's changes (writes, undo, redo, models followed), so what is worked out from it can be
	/// kept until it changes.
	/// @return The count.
	[[nodiscard]] std::uint64_t changes() const noexcept;
	/// How long it has waited for a database elsewhere (sql::Engine::waited()): time in which nothing was worked out
	/// here.
	/// @return It, in microseconds; 0 for a SQLite file.
	[[nodiscard]] std::int64_t waited() const noexcept;

	struct Impl; ///< The connection and statements (StoreImpl.hpp).

private:
	/// See over(). @param engine The connection. @param impl What is made of it.
	Store(const sql::Engine& engine, std::unique_ptr<Impl> impl);
	/// Counts a change and tells onChange.
	/// @param collection The collection that changed.
	void notify(const std::string& collection);

	friend struct UnitAccess; ///< Units (Unit.hpp).

	std::unique_ptr<Impl> impl_; ///< See Impl.
};

/// A query that tells when its results change: it brings them up to date after each change of its
/// collection (Store::refresh()) and emits onResults only if they differ.
class LiveQuery {
public:
	/// Starts watching.
	/// @param store The store; outlives the live query.
	/// @param query The query, as JSON (Query.hpp).
	/// @throws DataError If it is malformed.
	LiveQuery(Store& store, json query);
	~LiveQuery();
	LiveQuery(const LiveQuery&) = delete;
	LiveQuery& operator=(const LiveQuery&) = delete;
	LiveQuery(LiveQuery&&) = delete;
	LiveQuery& operator=(LiveQuery&&) = delete;

	/// The latest results.
	/// @return A list of records, or a count.
	[[nodiscard]] const json& results() const noexcept { return results_; }

	Signal<const json&> onResults; ///< The results changed.

private:
	Store& store_;            ///< The store.
	json query_;              ///< The query.
	std::string from_;        ///< Its collection.
	json results_;            ///< See results().
	std::uint64_t since_ = 0; ///< The store's changes() when results_ were brought up to date.
	Connection connection_;   ///< To the store's onChange.
};

} // namespace affresco::data
