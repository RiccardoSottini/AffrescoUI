#pragma once

/// @file
/// data::sql::Engine: another database under the same Database, Statement and Transaction (Sqlite.hpp), so that a store
/// is one body of code on both. SQLite is built in and needs none of this; another database is a module of its own
/// (modules/server/postgres).
///
/// The statements stay those of the modules that wrote them, in the SQL both understand: `?1` is a parameter,
/// `ON CONFLICT` says what a repeat does, `INTEGER` holds 64 bits. What can't be said once is a word of the Dialect.

#include "affresco/core/Json.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace affresco::data::sql {

/// What a transaction keeps others from doing meanwhile.
enum class Holds : std::uint8_t {
	Rows,   ///< Changing the rows it changed.
	Records ///< Writing records at all, in any process: what it read stays true until it ends.
};

/// How a database says the few things that differ. As it stands, SQLite's way.
///
/// A record's body is JSON; a value read out of one compares as SQLite's JSON functions have it: numbers before texts,
/// texts by their bytes, a field that isn't there as NULL. Every argument is SQL of the caller's: a column, or a
/// parameter (`?3`), never a value.
class Dialect {
public:
	/// A value in SQL.
	struct Value {
		std::string sql;   ///< It.
		bool text = false; ///< It is a text of a column, an id, and not a value out of a record's body.
	};

	Dialect() = default;
	virtual ~Dialect() = default;
	Dialect(const Dialect&) = delete;
	Dialect& operator=(const Dialect&) = delete;
	Dialect(Dialect&&) = delete;
	Dialect& operator=(Dialect&&) = delete;

	/// What the table `records` needs besides its columns for field() to read it. @return Statements, or "".
	[[nodiscard]] virtual const char* recordsToo() const { return ""; }
	/// A field of a body. @param body The column: `body`, `r1.body`. @param path The parameter with its path
	/// (`$.name`).
	/// @return It.
	[[nodiscard]] virtual Value field(const std::string& body, const std::string& path) const;
	/// What the store keeps of a record beside its body. @param column `id`, `created`, `updated`, or one of another
	/// table's (`r1.id`). @return It, as a value to compare or to sort by.
	[[nodiscard]] virtual Value own(const std::string& column) const;
	/// The id a field refers to. @param body The column. @param path The parameter with its path. @return A text.
	[[nodiscard]] virtual std::string referred(const std::string& body, const std::string& path) const;
	/// A comparison. @param value The value. @param op `=`, `!=`, `<`, `<=`, `>` or `>=`.
	/// @param operand The parameter. @return The condition: NULL where either is.
	[[nodiscard]] virtual std::string compare(const Value& value, std::string_view op,
	                                          const std::string& operand) const;
	/// Whether a value is one of a list. @param value The value. @param list The parameter, a JSON list.
	/// @return The condition.
	[[nodiscard]] virtual std::string within(const Value& value, const std::string& list) const;
	/// Whether a text holds another. @param value The text. @param part The parameter. @return The condition.
	[[nodiscard]] virtual std::string holds(const Value& value, const std::string& part) const;
	/// Whether a text begins with another. @param value The text. @param start The parameter. @return The condition.
	[[nodiscard]] virtual std::string starts(const Value& value, const std::string& start) const;
	/// Whether a list in a body has an item. @param body The column. @param path The parameter with its path.
	/// @param item The parameter. @return The condition.
	[[nodiscard]] virtual std::string has(const std::string& body, const std::string& path,
	                                      const std::string& item) const;
	/// Whether a list has one of a list's items. @param value The list. @param list The parameter, a JSON list.
	/// @return The condition.
	[[nodiscard]] virtual std::string hasOneOf(const Value& value, const std::string& list) const;
	/// What sorts by a value: what is missing comes first. @param value The value. @param descending The other way.
	/// @return What follows ORDER BY.
	[[nodiscard]] virtual std::string order(const Value& value, bool descending) const;

	/// Whether a column of texts is one of a list. @param column The column. @param list The parameter, a JSON list of
	/// texts. @return The condition.
	[[nodiscard]] virtual std::string isOneOf(const std::string& column, const std::string& list) const;
	/// The later of two times. @param one One. @param other The other. @return It.
	[[nodiscard]] virtual std::string later(const std::string& one, const std::string& other) const;
	/// What an INSERT ends with to give back a column of the row it made. @param column The column. @return It, or ""
	/// where Database::lastRow() says it.
	[[nodiscard]] virtual std::string givingBack(std::string_view column) const;
	/// What a query that picks a row to change ends with, so that two at once don't pick the same. @return It, or "".
	[[nodiscard]] virtual const char* skipTaken() const { return ""; }
};

/// SQLite's way. @return It.
[[nodiscard]] const Dialect& sqliteDialect() noexcept;

/// A statement prepared by another database: what Statement asks of it, with the same meaning.
class Cursor {
public:
	Cursor() = default;
	virtual ~Cursor() = default;
	Cursor(const Cursor&) = delete;
	Cursor& operator=(const Cursor&) = delete;
	Cursor(Cursor&&) = delete;
	Cursor& operator=(Cursor&&) = delete;

	/// Binds a text. @param index The parameter, from 1. @param value It.
	virtual void bind(int index, std::string_view value) = 0;
	/// Binds an integer. @param index The parameter, from 1. @param value It.
	virtual void bind(int index, std::int64_t value) = 0;
	/// Binds a JSON value, as what the parameter is compared with or stored in reads it. @param index The parameter,
	/// from 1. @param value It.
	virtual void bindValue(int index, const json& value) = 0;
	/// Steps to the next row. @return Whether there is one.
	virtual bool step() = 0;
	/// Ends its use: nothing stays bound.
	virtual void reset() noexcept = 0;
	/// A column as text. @param column From 0. @return It, "" for NULL; valid until the next step() or reset().
	[[nodiscard]] virtual std::string_view text(int column) const noexcept = 0;
	/// A column as an integer. @param column From 0. @return It, 0 for what isn't one.
	[[nodiscard]] virtual std::int64_t integer(int column) const noexcept = 0;
	/// Whether a column is NULL. @param column From 0. @return true if so.
	[[nodiscard]] virtual bool isNull(int column) const noexcept = 0;
};

/// A connection to another database, for one thread at a time. A failed call throws DataError: "io" when the database
/// can't be reached or refuses, "unique" for a value taken, "invalid" for one it can't hold.
class Engine {
public:
	Engine() = default;
	virtual ~Engine() = default;
	Engine(const Engine&) = delete;
	Engine& operator=(const Engine&) = delete;
	Engine(Engine&&) = delete;
	Engine& operator=(Engine&&) = delete;

	/// Its way of saying things. @return It.
	[[nodiscard]] virtual const Dialect& dialect() const noexcept = 0;
	/// Runs statements with no parameters: tables, their first rows. Many processes may do so at once. @param text
	/// They.
	virtual void run(const char* text) = 0;
	/// Prepares a statement. @param text It. @return It; must not outlive the engine.
	[[nodiscard]] virtual std::unique_ptr<Cursor> prepare(std::string_view text) = 0;
	/// Begins a transaction, or a part of the open one that can be undone by itself. @param holds What others can't do
	/// meanwhile (a part has what the whole has).
	virtual void begin(Holds holds) = 0;
	/// Keeps what the last begin() began.
	virtual void commit() = 0;
	/// Undoes what the last begin() began. It never throws: a connection that is lost has undone it.
	virtual void rollback() noexcept = 0;
	/// The rows the last statement changed. @return How many.
	[[nodiscard]] virtual int changes() const noexcept = 0;
	/// How long this connection has waited for its answers so far, and for others to let go of the records.
	/// @return It, in microseconds; 0 for one that doesn't say.
	[[nodiscard]] virtual std::int64_t waited() const noexcept { return 0; }
	/// Waits until another connection has committed a transaction that held Holds::Records. It may return early, and
	/// may miss one while the connection was lost: whoever waits looks for itself. @param most The longest wait, in ms.
	virtual void wait(std::int64_t most) = 0;
};

} // namespace affresco::data::sql
