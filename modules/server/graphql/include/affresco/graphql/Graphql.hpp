#pragma once

/// @file
/// The GraphQL binding of a server program (RFC 0009 section 6.2), as routes of the listener: GraphQL over HTTP, with
/// subscriptions as event streams.

#include "affresco/graphql/Operations.hpp"

#include <affresco/api/Api.hpp>
#include <affresco/http/Router.hpp>
#include <affresco/server/Program.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace affresco::graphql {

/// What the binding is handed.
struct GraphqlOptions {
	/// How the server is reached and who is who, as the HTTP binding is handed them. Its `secret`, `work`, `takesAsks`
	/// and `path` aren't used.
	api::ApiOptions api{};
	/// Registered operations, and who uses what. Kept from one program to the next. Null: in memory, for this router.
	std::shared_ptr<Ledger> ledger{};
	/// Whether an operation nobody registered is answered too (`:graphql {:open true}` in an infrastructure): for the
	/// computer it is written on.
	bool open = false;
	/// The time, in ms since 1970. Empty: this computer's.
	std::function<std::int64_t()> clock{};
	/// Where it is served; "" for what the program says (`:serve {:graphql "/graphql"}`), or `/graphql`.
	std::string path{};
};

/// Adds a program's GraphQL routes to a listener's:
///
/// - `POST /graphql`: `{"query" or "documentId": "sha256:...", "operationName", "variables"}`;
/// - `GET /graphql?documentId=...&variables=...`: the same, for what isn't a mutation;
/// - `GET /graphql/schema`: the schema of who asks, as text;
/// - `POST /graphql/operations`: registers `{"query"}`; for the roles that review the program (`:reviewers`).
///
/// Who asks has the schema of their first role, or of the one that `?role=` names, which is one of theirs. A
/// subscription is answered as an event stream (`Accept: text/event-stream`): a `next` for each answer, whole, and a
/// `complete` at its end.
///
/// A program that changes is added to another router, which the listener is given (http::Server::setRoutes()).
/// @param router The routes.
/// @param program The program that the server runs.
/// @param options What the binding is handed: `api.ask` and `api.post` at least.
void addGraphql(http::Router& router, const std::shared_ptr<const server::Program>& program, GraphqlOptions options);

} // namespace affresco::graphql
