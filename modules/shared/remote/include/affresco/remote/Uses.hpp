#pragma once

/// @file
/// What a client uses of a server: the names its built document says, for the server to tell what a change would break.

#include "affresco/core/Json.hpp"

#include <map>
#include <set>
#include <string>

namespace affresco::remote {

/// The queries, commands and topics of one server that a client names.
struct Uses {
	std::map<std::string, std::set<std::string>>
	    queries;                    ///< Each query, with the fields asked of it ("lines.dish.name"); none for all.
	std::set<std::string> commands; ///< The commands it runs.
	std::set<std::string> topics;   ///< The topics it hears.

	/// Adds a query. @param name Its name. @param pull What is asked of it, or null for all of it.
	void read(const std::string& name, const json& pull);
	/// The list as data, always written alike: `{"commands": [...], "queries": {"menu": [...]}, "topics": [...]}`.
	/// @return It.
	[[nodiscard]] json toJson() const;
	/// A short name for the list: two clients that use the same have the same.
	/// @return 16 hexadecimal digits of its SHA-256.
	[[nodiscard]] std::string hash() const;
};

} // namespace affresco::remote
