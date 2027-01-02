#pragma once

/// @file
/// data::sql: a thin RAII layer over SQLite: a connection, prepared statements with bound parameters, and
/// transactions. Every statement's text is a constant of the module that uses it; documents only ever give bound
/// values. Another database can stand under the same three classes (Engine.hpp).

#include "affresco/core/Json.hpp"
#include "affresco/data/Engine.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

struct sqlite3;
struct sqlite3_stmt;

namespace affresco::data::sql {

/// A database connection.
class Database {
public:
	/// Opens (or creates) a database file, or an in-memory one.
	/// @param file The file; empty for an in-memory database.
	/// @throws DataError "io" if it can't be opened.
	explicit Database(const std::filesystem::path& file);
	/// Uses another database. @param engine Its connection, not shared with another thread.
	explicit Database(std::shared_ptr<Engine> engine);
	~Database();
	Database(const Database&) = delete;
	Database& operator=(const Database&) = delete;
	Database(Database&&) = delete;
	Database& operator=(Database&&) = delete;

	/// Runs statements that take no parameters (the schema, pragmas).
	/// @param text The statements: constants of this module only.
	/// @throws DataError "io" on failure.
	void run(const char* text);

	/// The connection.
	/// @return It, or nullptr when it is another database's.
	[[nodiscard]] sqlite3* handle() const noexcept { return db_; }

	/// The other database, if it is one.
	/// @return It, or nullptr for SQLite.
	[[nodiscard]] Engine* engine() const noexcept { return engine_.get(); }
	/// How the database says what differs.
	/// @return It.
	[[nodiscard]] const Dialect& dialect() const noexcept { return engine_ ? engine_->dialect() : sqliteDialect(); }

	/// The rowid of the last insert.
	/// @return It; 0 for another database, whose statement gives it back (Dialect::givingBack()).
	[[nodiscard]] std::int64_t lastRow() const noexcept;

	/// Rows changed by the last statement.
	/// @return The count.
	[[nodiscard]] int changes() const noexcept;

	/// SQLite's last error, for messages.
	/// @return The text, "" for another database.
	[[nodiscard]] std::string error() const;

private:
	sqlite3* db_ = nullptr;          ///< The connection, for SQLite.
	std::shared_ptr<Engine> engine_; ///< Or another database's.
};

/// Copies a whole database into another one (SQLite's online backup), replacing what it held. Both are SQLite's.
/// @param from The database copied.
/// @param to The copy.
/// @throws DataError "io" on failure.
void copy(const Database& from, const Database& to);

/// A prepared statement, reset after each use.
class Statement {
public:
	/// Prepares a statement.
	/// @param database The connection; outlives the statement.
	/// @param text The statement: assembled only from this module's constants, values bound with bind().
	/// @throws DataError "io" if it doesn't prepare.
	Statement(Database& database, std::string_view text);
	~Statement();
	Statement(const Statement&) = delete;
	Statement& operator=(const Statement&) = delete;
	Statement(Statement&&) = delete;
	Statement& operator=(Statement&&) = delete;

	/// Binds a text.
	/// @param index The parameter, from 1.
	/// @param value The text.
	/// @return This statement.
	Statement& bind(int index, std::string_view value);
	/// Binds an integer.
	/// @param index The parameter, from 1.
	/// @param value The integer.
	/// @return This statement.
	Statement& bind(int index, std::int64_t value);
	/// Binds a JSON scalar as SQLite's JSON functions compare it: text, integer, real, 1 or 0, or NULL.
	/// @param index The parameter, from 1.
	/// @param value The value.
	/// @return This statement.
	Statement& bindValue(int index, const json& value);
	/// Binds NULL.
	/// @param index The parameter, from 1.
	/// @return This statement.
	Statement& bindNull(int index);

	/// Steps to the next row.
	/// @return true if there is one, false when done.
	/// @throws DataError "io" (or "limit" when the database is full) on failure.
	bool step();
	/// Runs it to the end, ignoring rows.
	void run();
	/// Resets it for another use, keeping nothing bound.
	void reset() noexcept;

	/// A column of the current row, as text.
	/// @param column From 0.
	/// @return The text ("" for NULL).
	[[nodiscard]] std::string text(int column) const;
	/// A column of the current row, as text, without a copy.
	/// @param column From 0.
	/// @return The text ("" for NULL), valid until the next step() or reset().
	[[nodiscard]] std::string_view textView(int column) const noexcept;
	/// A column of the current row, as an integer.
	/// @param column From 0.
	/// @return The integer.
	[[nodiscard]] std::int64_t integer(int column) const noexcept;
	/// Whether a column of the current row is NULL.
	/// @param column From 0.
	/// @return true if it is.
	[[nodiscard]] bool isNull(int column) const noexcept;

private:
	Database& database_;                ///< The connection.
	sqlite3_stmt* statement_ = nullptr; ///< The statement, for SQLite.
	std::unique_ptr<Cursor> cursor_;    ///< Or another database's.
};

/// A transaction: committed by commit(), rolled back if it goes out of scope first. Nested ones are savepoints.
class Transaction {
public:
	/// Begins one.
	/// @param database The connection; outlives it.
	/// @param holds What other processes can't do meanwhile, in another database: in SQLite one writes at a time.
	explicit Transaction(Database& database, Holds holds = Holds::Rows);
	~Transaction();
	Transaction(const Transaction&) = delete;
	Transaction& operator=(const Transaction&) = delete;
	Transaction(Transaction&&) = delete;
	Transaction& operator=(Transaction&&) = delete;

	/// Commits it.
	/// @throws DataError "io" on failure.
	void commit();

private:
	Database& database_; ///< The connection.
	bool done_ = false;  ///< Committed.
};

} // namespace affresco::data::sql
