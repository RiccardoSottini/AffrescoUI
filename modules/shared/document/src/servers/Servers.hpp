#pragma once

/// @file
/// format::Servers: the servers a screen is a client of (RFC 0009): one live connection to each, the queries it
/// watches for `data`, the topics that run the screen's commands, its commands, and the `connection` variable.

#include "ConnectionSpec.hpp"
#include "ServerSpec.hpp"

#include "affresco/core/Json.hpp"
#include "affresco/core/Network.hpp"
#include "affresco/core/Services.hpp"
#include "affresco/remote/Connection.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stop_token>
#include <string>
#include <string_view>

namespace affresco::format {

struct Engine;

/// The live connections of a screen to its servers.
///
/// Connections opens and closes them with the "connections" section, and hands their operations here. Everything a
/// server sends is data: it is shown, or given to a command the document names, and never evaluated. Invariants: a
/// command leaves only once its arguments fit the contract; a query's answer keeps being shown while the wire is lost;
/// nothing of the person stays once they sign out. Main thread only.
class Servers {
public:
	/// What a query's name under `data` shows now.
	struct Reading {
		const json* value;     ///< The answer; `[]` or null before the first. Valid until the next change.
		std::uint64_t version; ///< Another number each time the value is another.
	};
	/// Hears how a sign-in ended: nothing once signed in, else why not.
	using SignedIn = std::function<void(const std::optional<remote::Refusal>& refusal)>;

	/// The servers of an engine.
	/// @param engine The runtime; outlives this object.
	explicit Servers(Engine& engine) : engine_(engine) {}
	~Servers();
	Servers(const Servers&) = delete;
	Servers& operator=(const Servers&) = delete;
	Servers(Servers&&) = delete;
	Servers& operator=(Servers&&) = delete;

	/// Opens the connection to a server, with the session kept from last time if there is one.
	/// @param spec The connection, which has a contract.
	/// @param network The network, which allowed it; outlives the connection.
	void open(const ConnectionSpec& spec, network::Network& network);
	/// Closes every connection: commands waiting fail with "cancelled", and every answer is forgotten.
	void closeAll();
	/// Whether a connection is open, or trying to be.
	/// @param name Its name.
	/// @return Whether it is.
	[[nodiscard]] bool has(std::string_view name) const { return servers_.contains(name); }
	/// Follows the document: hears its topics, and checks what it asks against the contract its server gives now.
	/// @param document The built document.
	void follow(const json& document);
	/// The host's sign-in is another: a connection nobody signed in to tries the session it kept.
	void identityChanged();

	/// Runs a command, or reads a query once.
	/// @param server The connection.
	/// @param name The command, the query, or "undo" for the last command that can be taken back.
	/// @param call The call: finished with the answer, or failed with the refusal's kind and sentence.
	/// @return Why it can't start, or nothing.
	[[nodiscard]] std::optional<std::string> run(const std::string& server, const std::string& name,
	                                             const std::shared_ptr<services::Call>& call);

	/// What a query of the screen shows, watched from now on. A query whose needed argument is null waits for it.
	/// @param name The query's name in the document.
	/// @param declaration Its evaluated declaration.
	/// @return What it shows.
	[[nodiscard]] Reading read(const std::string& name, const json& declaration);
	/// What a query that was read shows now. @param name The query's name in the document. @return It.
	[[nodiscard]] Reading reading(const std::string& name) const {
		const Query& query = queries_.at(name);
		return {.value = &query.shown, .version = query.version};
	}
	/// Stops watching the queries the document no longer has.
	/// @param names Those it has.
	void keepOnly(const std::set<std::string, std::less<>>& names);

	/// Signs in to a server. Signing in again replaces who was signed in.
	/// @param server The connection.
	/// @param way "code", "token" or "session".
	/// @param secret It; never shown, kept or logged here.
	/// @param done Told how it ended, once; may be empty.
	/// @return Whether there is such a connection.
	bool signIn(std::string_view server, std::string way, std::string secret, SignedIn done);
	/// Signs out, here and on the server.
	/// @param server The connection.
	/// @return Whether there is such a connection.
	bool signOut(std::string_view server);

	/// The `connection` variable: for each server its `state` (`live`, `behind`, `offline`), `signedOut`, `viewer`,
	/// `waiting` commands, the last `refusal`, the `refused` queries, the command that can be taken back as `undo`,
	/// what no longer fits a server that changed as `outdated`, and what the viewer `may` run.
	/// @return It.
	[[nodiscard]] json variable() const;
	/// What the older `connections` variable says of a server.
	/// @param name The connection.
	/// @return `{online, pending, state, error}`; null if there is none.
	[[nodiscard]] json statusOf(std::string_view name) const;
	/// Whether a request goes to a server, where it waits for the wire however long that takes.
	/// @param request What a `request` step names: "shop.placeOrder".
	/// @return Whether it does.
	[[nodiscard]] bool waitsFor(std::string_view request) const { return has(request.substr(0, request.find('.'))); }

private:
	/// A query of the screen.
	struct Query {
		std::string server;        ///< Its connection.
		remote::Ask ask;           ///< What it asks.
		std::uint64_t watch = 0;   ///< The watch, or 0 while it waits for an argument.
		json shown;                ///< What it shows.
		json empty;                ///< What it shows without an answer: `[]` or null.
		std::uint64_t version = 0; ///< See Reading::version.
		bool stale = false;        ///< What it shows answers what it asked before.
	};
	/// A topic the screen hears.
	struct Topic {
		json declaration;        ///< Its entry in the document.
		std::uint64_t watch = 0; ///< The watch.
	};
	/// A command running, or a query read once.
	struct Running {
		std::shared_ptr<services::Call> call;                          ///< Where it reports.
		std::optional<std::stop_callback<std::function<void()>>> stop; ///< Forgets it when its call is stopped.
	};
	/// A server.
	struct Server {
		ConnectionSpec spec;                      ///< Its declaration.
		std::map<std::string, Topic> topics;      ///< The topics heard, by the document's name.
		std::map<std::uint64_t, Running> running; ///< Its calls, by their number on the connection.
		json refusal;                             ///< What the server refused last of a command, or null.
		json undo;         ///< `{"command", "token"}` of the last that can be taken back, or null.
		SignedIn signedIn; ///< Told when the sign-in in progress ends.
		/// The contract it is asked by: the document's, until the server gives another that is taken.
		std::shared_ptr<const remote::Contract> contract;
		std::shared_ptr<const remote::Contract> offered; ///< The newest the server gave, or null for none.
		bool known = true; ///< Whether the server still answers as `contract` says; else as `offered`.
		std::map<std::string, std::string> misfits; ///< What doesn't fit `offered`, by its place, each with a sentence.
		std::string unread;                         ///< Why the newest contract can't be read, or "".
		json told;         ///< What `connection` said last, `may` apart.
		std::unique_ptr<remote::Connection> live; ///< The connection (last: destroyed first).
	};

	/// The connection's options. @param spec The declaration. @return They.
	[[nodiscard]] remote::Options optionsOf(const ConnectionSpec& spec) const;
	/// Something about a connection changed: the sign-in waiting for it ends, and the screen hears if what it shows of
	/// it is different. @param name The connection.
	void changed(const std::string& name);
	/* Another contract of a server that changed (ServerChanges.cpp) */
	/// The server gives another contract. @param name The connection. @param contract It, as data.
	/// @param known Whether the server still answers as the one before says.
	void offered(const std::string& name, const json& contract, bool known);
	/// Checks what a document asks against the newest contract, and goes on with it if all of it fits, or if the server
	/// answers by it in any case: what doesn't fit is then no longer asked. @param server The connection.
	/// @param name Its name. @param document The document.
	void judge(Server& server, const std::string& name, const json& document);
	/// What a server says of a query now. @param server The connection. @param name The query in the document.
	/// @param theirs Its name at the server. @return It, or nullptr if it isn't asked any more.
	[[nodiscard]] static const json* offers(const Server& server, const std::string& name, const std::string& theirs);
	/// What of a document doesn't fit the newest contract of a server. @param server The connection. @param name Its
	/// name. @param document The document. @return A sentence for each, by its place: `queries.menu`.
	[[nodiscard]] static std::map<std::string, std::string> misfitsOf(const Server& server, const std::string& name,
	                                                                  const json& document);
	/// Why something isn't asked of a server that changed. @param server The connection. @param place `queries.menu`.
	/// @return A sentence, or nullptr if it is asked.
	[[nodiscard]] static const std::string* withheld(const Server& server, const std::string& place);
	/// Why a request can't be made of a server that changed. @param server The connection. @param name The command or
	/// the query. @param with Its arguments. @return A sentence, or std::nullopt.
	[[nodiscard]] static std::optional<std::string> requestWithheld(const Server& server, const std::string& name,
	                                                                const json& with);
	/// What `connection` says of a server that changed. @param server The connection. @return `{message, parts}`, or
	/// null while everything fits.
	[[nodiscard]] static json outdated(const Server& server);
	/// Ends the sign-in in progress if the connection is through, or refused. @param server It.
	static void endSignIn(Server& server);
	/// Watches what a query asks now, and shows what is known of it. @param name The query's name in the document.
	/// @param query It. @param offered The contract's query.
	/// @throws DocumentError If an argument isn't of its type.
	void watch(const std::string& name, Query& query, const json& offered);
	/// A query's answer, or its refusal, is another. @param name The query's name in the document.
	void answered(const std::string& name);
	/// Shows nothing for a query, and no longer watches it. @param query The query.
	void blank(Query& query);
	/// Shows a query's newest value. @param query It. @return Whether it is another one.
	bool refresh(Query& query) const;
	/// A topic says something: the document's command runs. @param server The connection. @param name The topic's name
	/// in the document. @param event What it says.
	void happened(const std::string& server, const std::string& name, const json& event);
	/// A command was answered. @param server The connection. @param id The call. @param command The command.
	/// @param outcome The answer.
	void done(const std::string& server, std::uint64_t id, const std::string& command, const remote::Outcome& outcome);
	/// Runs a command whose arguments fit. @param connection The connection. @param command Its name.
	/// @param with Its arguments. @param call Where it reports. @return Why it can't start, or nothing.
	std::optional<std::string> send(const std::string& connection, const std::string& command, json with,
	                                const std::shared_ptr<services::Call>& call);
	/// Reads a query once. @param name The connection. @param ask What to read. @param call Where it reports.
	/// @return Why it can't start, or nothing.
	std::optional<std::string> readOnce(const std::string& name, remote::Ask ask,
	                                    const std::shared_ptr<services::Call>& call);
	/// Keeps a call until it ends. @param name The connection. @param id Its number. @param call It. @param read
	/// Whether it reads once.
	void keep(const std::string& name, std::uint64_t id, const std::shared_ptr<services::Call>& call, bool read);
	/// Forgets a call, after the handler that ends it has returned. @param name The connection. @param id Its number.
	void forget(const std::string& name, std::uint64_t id);
	/// What the variable says of a server, `may` apart. @param server It. @param name Its name. @return It.
	[[nodiscard]] json describe(const Server& server, const std::string& name) const;
	/// Finds a server. @param name Its name. @return It, or nullptr.
	[[nodiscard]] Server* find(std::string_view name);

	Engine& engine_;                                             ///< The runtime.
	std::map<std::string, Query, std::less<>> queries_;          ///< The queries watched, by the document's name.
	std::map<std::string, Server, std::less<>> servers_;         ///< The connections, by name.
	std::uint64_t versions_ = 0;                                 ///< The last Reading::version given.
	std::shared_ptr<bool> alive_ = std::make_shared<bool>(true); ///< Work for later does nothing once it is reset.
};

} // namespace affresco::format
