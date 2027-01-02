#pragma once

/// @file
/// The servers a document reads from (RFC 0009), as rules: a connection's "server" and "contract", queries whose
/// "from" is `connection/query`, the "topics" section, and what the document uses of each server. All of it is checked
/// against the contract, so a name the server doesn't offer is said before the app runs.

#include "ConnectionSpec.hpp"

#include "affresco/core/Json.hpp"
#include "affresco/remote/Contract.hpp"
#include "affresco/remote/Uses.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace affresco::format {

/// A name on a server: `osteria/menu`.
struct RemoteName {
	std::string server; ///< The connection.
	std::string name;   ///< The query or the topic.
};

/// Reads a name on a server.
/// @param from A query's "from".
/// @return It, or std::nullopt if it names a collection of the app's own.
[[nodiscard]] std::optional<RemoteName> remoteName(const json& from);

/// Reads a connection that has a "server": its address, its contract, and an operation for each command and each query
/// of the contract, so that `request` steps and the reviewer's lines treat them as any connection's.
/// @param definition The connection's definition.
/// @param name Its name.
/// @param at Its place, for errors.
/// @return It.
/// @throws DocumentError If it is wrong.
[[nodiscard]] ConnectionSpec readServerConnection(const json& definition, const std::string& name,
                                                  const std::string& at);

/// Checks the "topics" section's shape: name -> {from, run, with}.
/// @param value The section.
/// @param name "topics".
/// @throws DocumentError If it is wrong.
void checkTopicsSection(const json& value, const std::string& name);

/// Checks what a document asks of its servers against their contracts: its queries, its topics, and the operations its
/// `request` steps name.
/// @param document The built document.
/// @throws DocumentError If a contract has no such query, field, argument, topic or command.
void checkServerUses(const json& document);

/// What a document uses of one server, from its built form, a program's code included.
/// @param document The built document.
/// @param server The connection.
/// @return It.
[[nodiscard]] remote::Uses usesOf(const json& document, const std::string& server);

/// What a query of a server answers, for the checker.
/// @param document The document.
/// @param query The query's declaration.
/// @return Its type, in typed state's words; `true` if it isn't known.
[[nodiscard]] json remoteShape(const json& document, const json& query);

} // namespace affresco::format
