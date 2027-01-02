#pragma once

/// @file
/// The HTTP binding of a server program (RFC 0009 sections 3.6 and 6.1): its queries, commands and topics by their
/// names, and its own routes, as routes of the listener.

#include <affresco/http/Router.hpp>
#include <affresco/server/Server.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>

namespace affresco::api {

/// Who sent a request.
struct Caller {
	server::Viewer viewer{}; ///< Who; nobody when its id is "".
	std::string session{};   ///< The session that says so, for what ends with it; "" for none.
};

/// What the binding is handed. Its functions are called on the listener's threads, several at once, and may wait; the
/// listener goes before anything they reach.
struct ApiOptions {
	/// Asks the running server something, where it lives, and waits for the answer. A question that isn't asked in
	/// time is never asked, and is answered with a refusal.
	std::function<server::Answer(std::function<server::Answer(server::Server&)> question)> ask{};
	/// Leaves something to do with the running server, and doesn't wait. @returns false if it never will be done.
	std::function<bool(std::function<void(server::Server&)> job)> post{};
	/// Says who sent a request, by its `authorization` header or its session's cookie; a refusal for a sign-in that is
	/// wrong or over. Empty: nobody ever is signed in.
	std::function<std::variant<Caller, server::Refusal>(const http::Call& call)> signIn{};
	/// The name of the session's cookie, the listener's own (http::ServerOptions::sessionCookie); "" for none.
	std::string sessionCookie{};
	/// Told that a stream of a session begins, with what ends it (which may be called at any time, from any thread);
	/// gives what to call once it has ended. Empty: nobody ends one from outside.
	std::function<std::function<void()>(const std::string& session, std::function<void()> end)> streaming{};
	/// A secret's value (`defsecret paymentsKey`); nothing if it isn't set. Empty: none is.
	std::function<std::optional<std::string>(const std::string& name)> secret{};
	/// What a route's body may do besides running commands; null for nothing more. Used where the server lives.
	std::shared_ptr<server::Work> work{};
	bool takesAsks = false; ///< Whether `POST /api/ask` is served, by another package: the contract says so then.
	/// Where the queries and the commands are served; "" for what the program says (`:serve {:http "/api"}`), or
	/// `/api`.
	std::string path{};
};

/// Adds a program's routes to a listener's:
///
/// - `GET /api/<query>`, once, or as an event stream for `Accept: text/event-stream`;
/// - `POST /api/<command>`, with `Idempotency-Key`;
/// - `POST /api/undo/<token>`;
/// - `GET /api/nodes/<id>`;
/// - `GET /api/topics/<topic>`, an event stream;
/// - `GET /api/contract` and `GET /api/openapi.json`, for the role of who asks;
/// - each `defroute`.
///
/// A program that changes is added to another router, which the listener is given (http::Server::setRoutes()).
/// @param router The routes.
/// @param program The program that the server runs.
/// @param options What the binding is handed: `ask` and `post` at least.
/// @throws std::invalid_argument With a sentence, if a route can't be served: its path is the binding's or is there
/// twice, it reads a header that is the engine's, or it is verified in a way this binding doesn't know; or if a query
/// or a command has the name of one of the binding's own paths.
void addApi(http::Router& router, std::shared_ptr<const server::Program> program, ApiOptions options);

} // namespace affresco::api
