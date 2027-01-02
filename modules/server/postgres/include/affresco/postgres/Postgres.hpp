#pragma once

/// @file
/// A PostgreSQL under a data::Store (`data::Store::over(openPostgres(...))`): the records of a server whose processes
/// are several (RFC 0009 sections 12.2 and 15).

#include <affresco/data/Engine.hpp>

#include <cstdint>
#include <memory>
#include <string>

namespace affresco::postgres {

/// Which database, and how it is reached.
struct Options {
	/// Its address, `postgresql://shop@db.example:5432/shop`. What follows `?` is only what says how the
	/// connection is secured: `sslmode`, `sslrootcert`, `sslcert`, `sslkey`, `channel_binding`, and
	/// `target_session_attrs`.
	std::string url;
	std::string password; ///< The user's password, apart from the address, which may be written down; or "".
	std::string schema = "affrescoui"; ///< Where its tables are: small letters, digits and _, at most 48.
	/// Whether a connection to another machine may go unencrypted, or to one that doesn't prove who it is. Without it,
	/// such an address is refused.
	bool unverified = false;
	std::int64_t connectMs = 5000;    ///< The longest wait for a connection.
	std::int64_t statementMs = 30000; ///< The longest a statement may take.
	std::int64_t lockMs = 10000;      ///< The longest wait for what another process holds.
	/// The longest a transaction may stand still, so that a process that hangs doesn't hold the records for ever.
	std::int64_t idleMs = 30000;
};

/// Opens a connection, and makes the schema if it isn't there. One that is lost is opened again when it is next needed:
/// what was under way fails, and what was committed is there.
/// @param options Which.
/// @return It, for one thread at a time.
/// @throws data::DataError "io" if the address is refused or can't be reached: the message holds no password.
[[nodiscard]] std::shared_ptr<data::sql::Engine> openPostgres(const Options& options);

} // namespace affresco::postgres
