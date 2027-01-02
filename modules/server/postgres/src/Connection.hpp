#pragma once

/// @file
/// A connection to PostgreSQL: statements prepared once, transactions, and what becomes of a connection that is lost.

#include "PostgresDialect.hpp"
#include "Settings.hpp"

#include <affresco/data/Engine.hpp>

#include <libpq-fe.h>

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::postgres {

/// What a statement gave.
using Given = std::unique_ptr<PGresult, decltype(&PQclear)>;

/// A statement, prepared on the connection there is now.
struct Plan {
	std::string text;         ///< It, its parameters numbered.
	bool reads = false;       ///< It only reads: it can be asked again.
	std::string name;         ///< What the database calls it.
	std::uint64_t epoch = 0;  ///< The connection it was prepared on (Connection::epoch_), 0 for none.
	std::vector<Oid> types{}; ///< What each parameter is.
};

/// See openPostgres().
///
/// What begins and ends a transaction waits for the next statement and travels with it, in one message: a write inside
/// a unit costs one round trip, not three, and a transaction nothing was asked in costs none.
class Connection final : public data::sql::Engine {
public:
	/// Connects. @param options To what.
	explicit Connection(const Options& options);

	[[nodiscard]] const data::sql::Dialect& dialect() const noexcept override { return dialect_; }
	void run(const char* text) override;
	[[nodiscard]] std::unique_ptr<data::sql::Cursor> prepare(std::string_view text) override;
	void begin(data::sql::Holds holds) override;
	void commit() override;
	void rollback() noexcept override;
	[[nodiscard]] int changes() const noexcept override { return changes_; }
	[[nodiscard]] std::int64_t waited() const noexcept override { return waited_; }
	void wait(std::int64_t most) override;

	/// Makes sure that a statement is prepared. @param plan It.
	void ready(Plan& plan);
	/// Asks a prepared statement. @param plan It. @param values Its parameters, as texts; std::nullopt for NULL.
	/// @return Its rows.
	[[nodiscard]] Given ask(Plan& plan, const std::vector<std::optional<std::string>>& values);

private:
	/// Opens it, or opens it again. Not twice in a second: who asks meanwhile is told at once.
	void connect();
	/// Opens it again if it is lost, where nothing would be lost with it.
	void reconnect();
	/// Whether nothing of the open transaction has been sent, or none is open. @return true if so.
	[[nodiscard]] bool isFresh() const noexcept { return depth_ == 0 || !sent_; }
	/// Sends what waits, then a statement. @param plan The statement, or nullptr for none. @param values Its values.
	/// @return Its rows, or nothing.
	Given send(const Plan* plan, const std::vector<std::optional<std::string>>& values);
	/// Writes what waits and a statement, as one message. @param plan The statement, or nullptr for none.
	/// @param values Its values. @return Whether all of it could be written.
	[[nodiscard]] bool write(const Plan* plan, const std::vector<std::optional<std::string>>& values) const;
	/// Reads what each statement of a message gave, up to its end. @param count How many they are.
	/// @param bad Gets what the first that failed gave, or nothing. @return What the last one gave.
	[[nodiscard]] Given readAll(std::size_t count, Given& bad) const;
	/// Reads what one statement gave. @return It.
	[[nodiscard]] Given read() const;
	/// Runs statements by themselves. @param text They, constants. @return What the last one gave.
	Given simply(const char* text) const;
	/// Fails with what the database said. @param given It.
	[[noreturn]] static void failed(const PGresult* given);
	/// Makes the schema, if it isn't there, and checks what it is connected to.
	void checkPlace() const;

	Settings settings_;                                       ///< What libpq is told.
	std::string schema_;                                      ///< Where the tables are.
	std::string channel_;                                     ///< What is told of a commit.
	PostgresDialect dialect_;                                 ///< See dialect().
	std::unique_ptr<PGconn, decltype(&PQfinish)> connection_; ///< It.
	std::uint64_t epoch_ = 0; ///< It grows with each connection, and when its statements go.
	std::uint64_t named_ = 0; ///< The statements named so far.
	std::map<std::string, std::shared_ptr<Plan>, std::less<>> plans_; ///< The statements, by what was written.
	std::vector<std::string> waiting_;                                ///< What goes before the next statement.
	int depth_ = 0;                                                   ///< The transactions and parts that are open.
	bool sent_ = false;                                               ///< Something of the open transaction was sent.
	bool tells_ = false;        ///< The open transaction holds the records: others are told.
	int changes_ = 0;           ///< See changes().
	std::int64_t waited_ = 0;   ///< See waited().
	std::uint64_t listens_ = 0; ///< The epoch it listens in, 0 for none.
	std::optional<std::chrono::steady_clock::time_point> refused_; ///< When it couldn't connect.
};

} // namespace affresco::postgres
