#pragma once

/// @file
/// What a server, its sessions and the calls they started share (Server.hpp).

#include "affresco/mcp/Server.hpp"

#include <atomic>
#include <map>
#include <mutex>
#include <set>
#include <utility>

namespace affresco::mcp {

/// What a server offers, and its open sessions.
struct Server::Impl {
	/// Starts with nothing offered.
	/// @param given What the server says of itself, and its limits.
	explicit Impl(ServerOptions given) : options(std::move(given)) {}

	const ServerOptions options;                         ///< What it says of itself, and its limits.
	mutable std::mutex mutex;                            ///< Guards what follows.
	std::vector<Tool> tools;                             ///< In the order they were added.
	std::vector<Resource> resources;                     ///< In the order they were added.
	std::vector<ResourceTemplate> templates;             ///< In the order they were added.
	std::vector<Prompt> prompts;                         ///< In the order they were added.
	std::vector<std::weak_ptr<Session::State>> sessions; ///< The open ones, and some that closed.

	/// Gives the open sessions, letting go of the closed ones.
	/// @return They.
	std::vector<std::shared_ptr<Session::State>> open();
	/// Tells every session that a list changed, if the server said its lists change.
	/// @param list "tools", "resources" or "prompts".
	void changed(std::string_view list);
};

/// What a session shares with the calls it started.
struct Session::State {
	std::shared_ptr<Server::Impl> server;                        ///< What is offered.
	Send send;                                                   ///< Sends a message to the client.
	std::any context;                                            ///< What handlers may ask for.
	Events events;                                               ///< What to call.
	mutable std::mutex mutex;                                    ///< Guards what follows but `sending`.
	std::mutex sending;                                          ///< Held while a message is sent, so each is whole.
	bool open = true;                                            ///< False once closed: nothing is sent any more.
	bool isReady = false;                                        ///< The client said it is initialized.
	std::set<std::string, std::less<>> subscriptions;            ///< The resources it follows.
	std::map<std::string, std::weak_ptr<Request::Impl>> running; ///< The calls not answered yet, by id (as JSON).

	/// Sends a message, unless the session closed.
	/// @param message The message.
	/// @param about The request it belongs to, or null.
	void write(const json& message, const json& about);
	/// Sends a request's result.
	/// @param id The request's id.
	/// @param result The result.
	void result(const json& id, json result);
	/// Sends a JSON-RPC error.
	/// @param id The request's id, or null if it couldn't be read.
	/// @param code The error's code.
	/// @param message What the client is told.
	void error(const json& id, ErrorCode code, std::string_view message);
	/// Sends a notification if the client is ready.
	/// @param method Its method.
	/// @param params Its parameters; null for none.
	/// @return Whether it was sent.
	bool notify(std::string_view method, json params);
};

/// What a request answers through. The session holds it weakly by its id; the handler's Request owns it.
struct Request::Impl {
	std::weak_ptr<Session::State> session; ///< The session it came by.
	json id;                               ///< Its id.
	std::string name;                      ///< What is asked for.
	json arguments = json::object();       ///< Its arguments.
	std::any context;                      ///< The session's.
	json progressToken;                    ///< What its progress is told with; null if nobody asked.
	std::atomic<bool> cancelled = false;   ///< Nobody waits for the answer any more.
	std::atomic<bool> answered = false;    ///< An answer was given (or the call was cancelled).
	std::mutex mutex;                      ///< Guards `onCancel`.
	std::function<void()> onCancel;        ///< Called when it is cancelled.

	/// Marks it cancelled and says so to its handler.
	void cancel();
	/// Takes the right to answer, and the call off the session's list.
	/// @return The session to answer through, or null if it was answered, cancelled or closed.
	std::shared_ptr<Session::State> settle();
};

} // namespace affresco::mcp
