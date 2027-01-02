#pragma once

/// @file
/// The connections of the live binding, on the thread of the server's home. Binding.cpp joins them to the sockets.

#include "affresco/live/Binding.hpp"

#include <affresco/http/Socket.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace affresco::live {

/// One client. What isn't atomic or const is touched by the home's thread only.
struct Connection {
	std::string key;                      ///< Its name for the server, which counts its watches by it.
	std::shared_ptr<http::Socket> socket; ///< Where it is told things, from any thread.
	std::string address;                  ///< Where it comes from.
	std::string cookie;                   ///< The session's cookie it came with, or "".
	bool page = false;                    ///< It is a web page: it is never given a session that a script can read.
	std::chrono::steady_clock::time_point opened; ///< When.

	std::atomic<std::size_t> underWay{0}; ///< Its messages that wait to be answered.
	std::string line;                     ///< The line its jobs wait in (server::Home::post): its own thread's only.
	std::atomic<bool> closed{false};      ///< Its socket has closed.

	std::optional<signin::SignedIn> who;            ///< Who it speaks for, once signed in.
	std::string caller;                             ///< Whose jobs its are: theirs then, before that its address's.
	/// The versions of the models in the contract it holds: it is answered as that says until it takes another.
	std::shared_ptr<const std::map<std::string, int>> knows;
	std::string client;                             ///< The client of the app it says it is: `guest`.
	std::map<std::uint64_t, std::uint64_t> watches; ///< Its watches: its number, and the server's.
};

/// All of them, and what they share.
struct Hub : std::enable_shared_from_this<Hub> {
	/// Holds none yet. @param home Where the server is. @param signIn Who is who. @param options How it serves.
	Hub(server::Home& home, std::shared_ptr<signin::SignIn> signIn, Options options);

	/// Does what a message asks. @param server The server. @param from Whose it is. @param message It, read.
	void take(server::Server& server, const std::shared_ptr<Connection>& from, const Incoming& message);
	/// Forgets a connection, with its watches. @param server The server. @param gone It.
	void leave(server::Server& server, const std::shared_ptr<Connection>& gone);
	/// Looks after them: those that closed, those that never signed in, and some of the others in turn, whose session
	/// may have ended. @param server The server.
	void tend(server::Server& server);
	/// Ends those whose sign-in no longer stands. @param server The server.
	void checkAll(server::Server& server);

	server::Home& home;                                             ///< See the constructor.
	std::shared_ptr<signin::SignIn> signIn;                         ///< See the constructor.
	const Options options;                                          ///< See the constructor.
	std::map<std::string, Verb> verbs;                              ///< Those that packages added.
	std::atomic<std::uint64_t> opened{0};                           ///< How many there have been: the next one's key.
	std::atomic<std::size_t> open{0};                               ///< How many there are.
	std::map<std::string, std::shared_ptr<Connection>> connections; ///< By key: the home's thread only.

private:
	/// Sends something once the job is over. @param to Whom. @param text It. @param first Before what the job caused.
	void send(const std::shared_ptr<Connection>& to, std::string text, bool first = true);
	/// Signs a connection in. @param server The server. @param from It. @param hello What it says.
	void greet(server::Server& server, const std::shared_ptr<Connection>& from, const Hello& hello);
	/// Takes the contract a connection says it holds, and welcomes it. @param server The server. @param from It.
	/// @param hello What it said: the contract it holds, or "", and the list of what it uses.
	void welcome(server::Server& server, const std::shared_ptr<Connection>& from, const Hello& hello);
	/// Takes the list of what a connection's client uses. @param from It. @param used The list.
	void use(const std::shared_ptr<Connection>& from, const Used& used);
	/// Does a call. @param server The server. @param from Whose. @param call It.
	void call(server::Server& server, const std::shared_ptr<Connection>& from, const Call& call);
	/// Begins a watch. @param server The server. @param from Whose. @param call It.
	void watch(server::Server& server, const std::shared_ptr<Connection>& from, const Call& call);
	/// Tells a watcher. @param to Whom. @param id Its number for the watch. @param topic The topic, or "".
	/// @param change What.
	void tell(const std::shared_ptr<Connection>& to, std::uint64_t id, const std::string& topic,
	          const server::Change& change);
	/// Signs out, on every connection of the session. @param server The server. @param from Who asks.
	void signOut(server::Server& server, const std::shared_ptr<Connection>& from);
	/// Whether a connection's sign-in stands, with the roles it had. @param server The server. @param one It.
	/// @return true if so, or if it hasn't signed in.
	bool stands(server::Server& server, Connection& one) const;
	/// Ends a connection: its watches, then its socket. @param server The server. @param one It. @param why Why.
	void end(server::Server& server, const std::shared_ptr<Connection>& one, const server::Refusal& why);

	std::uint64_t lastNumber_ = 0;            ///< The change last written out (server::Change::number).
	std::shared_ptr<const std::string> last_; ///< It, for all who are told the same.
	std::int64_t endings_ = 0;                ///< signin::SignIn::endings(), as last seen.
	std::string looked_;                      ///< The key of the connection looked at last by tend().
};

} // namespace affresco::live
