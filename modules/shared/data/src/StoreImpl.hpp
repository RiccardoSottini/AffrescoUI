#pragma once

/// @file
/// data::Store::Impl: the connection, the cached models and the pieces the store's files share: reading and
/// writing rows, the journal, checks of references and uniqueness.

#include "affresco/data/Sqlite.hpp"

#include "affresco/data/Store.hpp"

#include <deque>
#include <map>
#include <memory>
#include <set>

namespace affresco::data {

/// A record as it lies in the database: its body holds every field it was given, declared or not.
struct Row {
	std::int64_t sequence = 0; ///< Its place in the order records were stored in.
	std::string id;            ///< Its id.
	std::int64_t created = 0;  ///< When it was stored.
	std::int64_t updated = 0;  ///< When it last changed.
	json body;                 ///< Its fields, the undeclared ones too.
};

/// What a Store holds: the connection, its prepared statements, the models it follows and the writes since.
struct Store::Impl {
	/// Opens the database and makes its tables.
	/// @param path The file, or empty for memory.
	explicit Impl(std::filesystem::path path);
	/// Makes the tables in another database.
	/// @param engine Its connection.
	explicit Impl(std::shared_ptr<sql::Engine> engine);

	/// Statements prepared once, by their text (a constant of the module, or assembled from constants).
	using Statements = std::map<std::string, std::unique_ptr<sql::Statement>, std::less<>>;
	static constexpr std::size_t maxStatements = 64; ///< Statements kept: when full, they are all let go.

	sql::Database db;                    ///< The connection.
	Statements statements;               ///< Kept for their next use (Prepared); after db, so they go before it.
	std::filesystem::path file;          ///< See Store::file().
	Evaluator evaluate;                  ///< Migration and import expressions.
	std::function<std::int64_t()> clock; ///< Records' times.
	std::string idPrefix;                ///< See Store::setIdPrefix().
	Models models;                       ///< The models followed last.
	json section;                        ///< Their section, as written.
	std::int64_t group = 0;              ///< The batch's group of writes, while one is open.
	int batches = 0;                     ///< Batches open.
	std::uint32_t untrimmed = 0;         ///< Entries journaled: every trimEvery-th trims.
	std::uint32_t counted = 0;           ///< Rows added to another database: every trimEvery-th counts them.
	bool elsewhere = false;              ///< What is written is another device's (Store::take()).
	std::set<std::string> changed;       ///< Collections changed by the running follow().
	std::uint64_t changes = 0;           ///< See Store::changes().
	bool verify = false;                 ///< Verify mode: see Store::refresh().
	bool units = false;                  ///< The tables of units are there (Unit.cpp).
	bool holding = false;                ///< A Unit is open: onChange waits until it is kept.
	std::set<std::string> held;          ///< The collections it wrote.
	bool processes = false;              ///< The tables of processes are there (Processes.cpp).
	bool readsThrough = false;           ///< The records have newer models than those followed (data::readThrough()).
	Models newer;                        ///< The records' models, where another process followed newer ones.
	std::string newerHash;               ///< Which, or "" (catchUp()).
	std::deque<std::uint64_t> ownUnits;  ///< The last units committed here (data::wroteItself()).
	static constexpr std::size_t maxOwn = 1024; ///< How many of them.

	/// A write to a record, as Store::refresh() follows it; with no id, the models followed (everything).
	struct Touch {
		std::uint64_t change = 0;        ///< `changes` when it was made.
		std::string collection;          ///< The record's collection.
		std::string id;                  ///< The record ("": every record of every collection).
		bool moved = false;              ///< Inserted or deleted: its place in the stored order may differ.
		std::vector<std::string> fields; ///< The fields it wrote (empty: any).
		bool made = false;               ///< Inserted: it wasn't there before.
	};
	/// What was written to one record since a change: Touches merged.
	struct Touched {
		std::string id;                  ///< The record.
		bool moved = false;              ///< Inserted or deleted.
		bool all = false;                ///< Any field may have changed.
		std::vector<std::string> fields; ///< Else these.
	};
	static constexpr std::size_t maxTouches = 1024; ///< Touches kept: refresh() reads older ones whole.
	static constexpr std::size_t maxTouched = 64;   ///< Records refresh() follows one by one, at most.
	std::deque<Touch> touches;                      ///< The newest writes, oldest first.
	std::uint64_t touchesFrom = 0;                  ///< touches hold every write since this change.

	/// Notes a write for refresh().
	/// @param collection The collection ("" with an empty id).
	/// @param id The record, or "" for everything (the models followed).
	/// @param moved Whether the record was inserted or deleted.
	/// @param fields The fields written (empty: any).
	void touch(const std::string& collection, const std::string& id, bool moved, std::vector<std::string> fields = {});

	/// The records of a collection written since a change.
	/// @param collection The collection.
	/// @param since The change.
	/// @return They, or std::nullopt if they can't be told one by one (older than touches, the models followed, more
	/// than maxTouched).
	[[nodiscard]] std::optional<std::vector<Touched>> touchedSince(const std::string& collection,
	                                                               std::uint64_t since) const;

	/// Reads the models kept in the database (after opening, or after a copy).
	void loadModels();

	/// Inside a unit, looks whether another process has followed other models since: what is written from then on fits
	/// them too. It asks another database only: the program of a file is one.
	/// @throws DataError "model" if they can't hold this store's own.
	void catchUp();
	/// Takes models that the records' own hold for this store's, and leaves the records (data::readThrough()).
	/// @param next The models.
	/// @throws DataError "model" if the records' own don't hold them.
	void readThrough(const json& next);
	/// A record as it is stored where the records have newer models: with what those add.
	/// @param collection Its collection. @param body It, as this store's models have it. @return It.
	/// @throws DataError "invalid" if it doesn't fit them.
	[[nodiscard]] json fitNewer(const std::string& collection, const json& body) const;

	/// The model of a collection the store holds.
	/// @param collection The collection.
	/// @param where Its place, for errors.
	/// @return The model.
	/// @throws DataError "model" if there is none.
	[[nodiscard]] const Model& modelOf(const std::string& collection, const std::string& where) const;

	/// The version a collection is stored at.
	/// @param collection The collection.
	/// @return It, or std::nullopt if the store has never held it.
	[[nodiscard]] std::optional<int> storedVersion(const std::string& collection);

	/// Reads a row.
	/// @param collection The collection.
	/// @param id The record.
	/// @return It, or std::nullopt.
	[[nodiscard]] std::optional<Row> row(const std::string& collection, const std::string& id);

	/// A batch of rows in the order they were stored, from a place on.
	/// @param collection The collection.
	/// @param after Rows after this sequence.
	/// @param count At most this many.
	/// @return They.
	[[nodiscard]] std::vector<Row> rows(const std::string& collection, std::int64_t after, std::size_t count);

	/// Writes a row's body and time.
	/// @param collection The collection.
	/// @param row The row.
	/// @param fields The fields that changed, for refresh() (empty: any).
	void writeBody(const std::string& collection, const Row& row, std::vector<std::string> fields = {});

	/// Whether a row lies at a sequence.
	/// @param sequence The sequence.
	/// @return Whether one does, of any collection.
	[[nodiscard]] bool taken(std::int64_t sequence);

	/// Adds a row (at its sequence, if it has one and no other row took it since; else at the end).
	/// @param collection The collection.
	/// @param row The row; its sequence is set.
	void insertRow(const std::string& collection, Row& row);

	/// Runs an INSERT that ends with `dialect().givingBack("seq")`.
	/// @param write It, its values bound.
	/// @return The number its row was given.
	[[nodiscard]] std::int64_t numbered(sql::Statement& write) const;

	/// Deletes a row.
	/// @param collection The collection.
	/// @param id Its id.
	void deleteRow(const std::string& collection, const std::string& id);

	/// The number of rows of a collection.
	/// @param collection The collection.
	/// @return It.
	[[nodiscard]] std::size_t rowCount(const std::string& collection);

	/// A record as screens read it: its declared fields only.
	/// @param model Its model.
	/// @param row The row (its fields are moved).
	/// @return The record.
	[[nodiscard]] static Record recordOf(const Model& model, Row row);
	/// A record as screens read it (Record::toJson()), built from its row once: the fields are moved.
	/// @param model Its model.
	/// @param row The row (its id and declared fields are moved out).
	/// @return `{"id", "created", "updated", ...fields}`, the fields in the model's order.
	[[nodiscard]] static json recordJson(const Model& model, Row row);
	/// The row a statement stepped to, its columns `seq, id, created, updated, body`.
	/// @param read The statement.
	/// @return The row.
	/// @throws DataError "io" if its body is damaged.
	[[nodiscard]] static Row rowAt(const sql::Statement& read);

	/// Checks the references and unique fields of a record about to be stored.
	/// @param model The model.
	/// @param fields Its declared fields.
	/// @param id Its id (skipped by the unique check).
	/// @param where Its place.
	/// @throws DataError "reference" or "unique".
	void checkLinks(const Model& model, const json& fields, const std::string& id, const std::string& where);

	/// Has what refers to a record about to be deleted let go of it.
	/// @param collection The record's collection.
	/// @param id The record.
	/// @param author Who deletes it.
	/// @param touched Gets the collections of the records that changed.
	/// @throws DataError "reference" if one may not let go.
	void releaseReferences(const std::string& collection, const std::string& id, const std::string& author,
	                       std::set<std::string>& touched);

	/// Journals a write (in the open batch's group, or a group of its own), and drops what redo held.
	/// @param author Who.
	/// @param action "insert", "update" or "delete".
	/// @param collection The collection.
	/// @param id The record.
	/// @param sequence The row's sequence.
	/// @param before The row before (null for an insert).
	/// @param after The row after (null for a delete).
	void journal(const std::string& author, const char* action, const std::string& collection, const std::string& id,
	             std::int64_t sequence, const json& before, const json& after);

	/// The next free generated id of a collection.
	/// @param collection The collection.
	/// @return It.
	[[nodiscard]] std::string nextId(const std::string& collection);
	static constexpr std::uint32_t trimEvery = 256; ///< Entries between two looks at how many there are.
	/// Has the journal keep to its bounds (Limits).
	void trim();

	/// Notes that another device changed a record: a group of this store's that wrote it is no longer undone or
	/// redone, so that neither takes back what that device did.
	/// @param collection The collection.
	/// @param id The record.
	void changedElsewhere(const std::string& collection, const std::string& id);

	/// Applies every record of the models' changes: what follow() and plan() share.
	/// @param next The models.
	/// @param author Who.
	/// @param oldState For importFrom.
	/// @return The report; throws nothing for records that don't fit (the report says so).
	FollowReport apply(const json& next, const std::string& author, const json* oldState);
};

/// A statement of a store, prepared once and kept for the next use of the same text: reset, its values let go,
/// when the handle goes. A text already in use (a nested use) gets a statement of its own, kept when it goes if the
/// first one isn't back by then.
class Prepared {
public:
	/// Takes the kept statement of a text, or prepares one.
	/// @param impl The store.
	/// @param text The statement: assembled only from the module's constants, values bound.
	/// @throws DataError "io" if it doesn't prepare.
	Prepared(Store::Impl& impl, std::string_view text);
	~Prepared();
	Prepared(const Prepared&) = delete;
	Prepared& operator=(const Prepared&) = delete;
	Prepared(Prepared&&) = delete;
	Prepared& operator=(Prepared&&) = delete;

	/// The statement.
	/// @return It.
	[[nodiscard]] sql::Statement& operator*() const noexcept { return *statement_; }
	/// The statement.
	/// @return It.
	[[nodiscard]] sql::Statement* operator->() const noexcept { return statement_; }

private:
	Store::Impl::Statements& statements_;     ///< Where it is kept.
	Store::Impl::Statements::node_type kept_; ///< The kept statement taken, or empty.
	std::string text_;                        ///< Else its text,
	std::unique_ptr<sql::Statement> made_;    ///< and the statement prepared.
	sql::Statement* statement_ = nullptr;     ///< The one in use.
};

/// What the journal's `state` says of a group of writes.
struct JournalState {
	static constexpr std::int64_t Done = 0;    ///< Undo takes it back.
	static constexpr std::int64_t Undone = 1;  ///< Redo brings it back.
	static constexpr std::int64_t Settled = 2; ///< Neither: a new write came after it was undone.
	static constexpr std::int64_t ChangedElsewhere =
	    3;                                       ///< Another device changed one of its records since: undo says so.
	static constexpr std::int64_t Elsewhere = 4; ///< Another device's (Store::take()).
};

/// A row's body and times as a record's JSON with its sequence, for the journal and the archive.
/// @param row The row.
/// @return `{"id", "created", "updated", ...body}`.
[[nodiscard]] json rowJson(const Row& row);

/// A row from what rowJson() gave.
/// @param value The JSON.
/// @param sequence Its sequence.
/// @return The row.
[[nodiscard]] Row rowFrom(const json& value, std::int64_t sequence);

/// Reads JSON the store wrote (a record's body, a model, a journal entry): a file damaged since is refused
/// like any other failure of the store, never with an exception callers don't expect.
/// @param text The text.
/// @return Its value.
/// @throws DataError "io" if it isn't JSON, or nests too deeply.
[[nodiscard]] json stored(std::string_view text);

/// Reads a JSON object the store wrote (a record's body, an archived one, a journal entry's values, a model):
/// a file damaged since into any other value is refused, as stored() refuses text that isn't JSON.
/// @param text The text.
/// @return The object.
/// @throws DataError "io" if it isn't a JSON object, or nests too deeply.
[[nodiscard]] json storedObject(std::string_view text);

/// Whether two values of a field are the same to a query: of one type and equal, lists and objects as text
/// (as SQL compares and sorts them).
/// @param a One.
/// @param b The other.
/// @return true if they are.
[[nodiscard]] bool sameValue(const json& a, const json& b);

/// The time now, from the system clock.
/// @return ms since 1970, UTC.
[[nodiscard]] std::int64_t systemNow();

} // namespace affresco::data
