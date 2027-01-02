#pragma once

/// @file
/// The live binding on the listener: a WebSocket for each client, signed in once, whose calls go to the server's home
/// and whose watches are told as records change.

#include <affresco/http/Router.hpp>
#include <affresco/live/Messages.hpp>
#include <affresco/server/Home.hpp>
#include <affresco/signin/SignIn.hpp>

#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace affresco::live {

/// How the binding serves.
struct Options {
	std::string path = "/live";              ///< Where (`:serve {:live "/live"}`).
	std::size_t messageKb = 64;              ///< The longest message (`:limits {:bodyKb 64}`).
	std::size_t underWay = 64;               ///< The calls of one connection that may wait for their answers.
	std::chrono::milliseconds hello{15'000}; ///< How long a connection may be open without signing in.
	/// The commit of the contract a viewer is given; empty for the program's own commit.
	std::function<std::string(const server::Server&, const server::Viewer&)> contract{};
	/// The versions the models had at the commit of an older contract, for a client that comes back with it
	/// (server::Request::knows); nullptr if it isn't known. Empty: only the contract that is given is known.
	std::function<std::shared_ptr<const std::map<std::string, int>>(const std::string& commit)> versions{};
	/// Told at each `hello` which list a client says it uses, by its hash. Gives whether the list is known, else the
	/// client is asked for it (`"wants": ["uses"]`). Empty: it is never asked.
	std::function<bool(const server::Viewer& viewer, const std::string& client, const std::string& hash)> knowsUses{};
	/// Takes the list of what a client uses (Used). Gives why it isn't kept, or nothing.
	std::function<std::optional<server::Refusal>(const server::Viewer& viewer, const std::string& client,
	                                             const std::string& hash, const json& uses)>
	    takesUses{};
};

/// Sends a message back to whoever asked. Safe to call from any thread, once or more.
using Reply = std::function<void(const json& message)>;
/// Does a verb that a package adds. Called from a job of the home, so it doesn't wait: what takes time answers later.
/// @p viewer is who the connection speaks for, whatever the message says. The reply is sent as it is, so it holds a
/// `type` and the call's `id`.
using Verb =
    std::function<void(server::Server& server, const server::Viewer& viewer, const Other& asked, const Reply& reply)>;

struct Hub;

/// The live binding. It ends before the home it was given, and after the listener it added its route to.
class Binding {
public:
	/// Serves a home.
	/// @param home Where the server is. @param signIn Who is who. @param options How.
	Binding(server::Home& home, std::shared_ptr<signin::SignIn> signIn, Options options = {});
	~Binding();
	Binding(const Binding&) = delete;
	Binding& operator=(const Binding&) = delete;
	Binding(Binding&&) = delete;
	Binding& operator=(Binding&&) = delete;

	/// Adds a verb: `ask`, `propose`, `review`, `decide`, `space` or `contract`. Before that it is refused by its name.
	/// Called before the listener starts.
	/// @param verb Its name. @param does It.
	void on(const std::string& verb, Verb does);
	/// Adds the route that takes the WebSockets. @param router Gets it.
	void add(http::Router& router);
	/// Tells those who are signed in something nobody asked for: a new contract, a client's revision. From a job of the
	/// home; it is said after what the job answers.
	/// @param written The message for a viewer and the client they said they use, or std::nullopt for none.
	void
	tell(const std::function<std::optional<json>(const server::Viewer& viewer, const std::string& client)>& written);
	/// Ends the connections whose sign-in no longer stands: after a change of who has which role. From any thread.
	void look();
	/// Tells every client that the server is stopping, for it to connect again: before http::Server::drain().
	void moving();
	/// How many connections are signed in, waiting for a hello or closing. @return The number.
	[[nodiscard]] std::size_t connections() const;

private:
	std::shared_ptr<Hub> hub_; ///< What it holds (src/Hub.hpp).
};

} // namespace affresco::live
