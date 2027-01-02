#pragma once

/// @file
/// data::Where: where records are kept, chosen in one place and opened by everyone who needs a connection of their own:
/// a server's threads, its sessions, its tools. A SQLite file, memory, or another database (Engine.hpp).

#include <affresco/data/Engine.hpp>
#include <affresco/data/Sqlite.hpp>
#include <affresco/data/Store.hpp>

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace affresco::data {

/// Where records are kept. Each open() and connect() is a connection of its own; those in memory share nothing.
struct Where {
	/// Opens a connection to another database. Safe on any thread. It throws DataError "io".
	using Connect = std::function<std::shared_ptr<sql::Engine>()>;

	/// In memory.
	Where() = default;
	/// In a SQLite file. @param path It; empty for memory.
	Where(std::filesystem::path path) : file(std::move(path)) {} // NOLINT(*-explicit-*): a file is a place
	/// In another database. @param opens Opens a connection. @param called What a person calls it.
	Where(Connect opens, std::string called) : connects(std::move(opens)), name(std::move(called)) {}

	std::filesystem::path file{}; ///< The SQLite file; empty for memory, and for another database.
	Connect connects{};           ///< Opens another database, or empty.
	std::string name{};           ///< What a person calls another database: `a PostgreSQL`.

	/// Whether several processes may keep their records here at once. @return true if so.
	[[nodiscard]] bool isShared() const noexcept { return static_cast<bool>(connects); }
	/// What a person calls it. @return The file, the database's name, or "memory".
	[[nodiscard]] std::string text() const;
	/// Opens the records. @return A store. @throws DataError "io" if it can't be opened.
	[[nodiscard]] Store open() const;
	/// Opens the records, for who decides when they close. @return As open().
	[[nodiscard]] std::unique_ptr<Store> openOwned() const;
	/// Opens a connection, for tables of one's own beside the records. @return It.
	/// @throws DataError "io" if it can't be opened.
	[[nodiscard]] sql::Database connect() const;
};

} // namespace affresco::data
