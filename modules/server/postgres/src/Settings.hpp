#pragma once

/// @file
/// From an address to what libpq is told: what is allowed in it, and how the connection is secured.

#include "affresco/postgres/Postgres.hpp"

#include <map>
#include <string>

namespace affresco::postgres {

/// What libpq is told, by its own names, and what that means.
struct Settings {
	std::map<std::string, std::string> told; ///< `host`, `sslmode`...
	bool here = false;                       ///< The database is on this machine.
	bool encrypted = false;                  ///< The connection has to be encrypted.
};

/// Reads an address, and fills in what it leaves out. @param options It, and the rest. @return It.
/// @throws data::DataError "io" if it isn't an address, says what it may not, or would send records in the open.
[[nodiscard]] Settings settingsOf(const Options& options);

/// Whether a name can be a schema here: small letters, digits and _, not first a digit, at most 48. @param name It.
/// @return true if so.
[[nodiscard]] bool isSchema(const std::string& name) noexcept;

} // namespace affresco::postgres
