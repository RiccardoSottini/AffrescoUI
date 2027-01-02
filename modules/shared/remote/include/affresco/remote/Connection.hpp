#pragma once

/// @file
/// The live connection of a client to a server: one WebSocket that carries every query it watches, every topic it
/// hears and every command it runs, and that comes back by itself when it is lost.

#include "affresco/core/Json.hpp"
#include "affresco/core/Network.hpp"
#include "affresco/remote/Messages.hpp"
#include "affresco/remote/Uses.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <variant>

namespace affresco::remote {

/// How fresh what a connection shows is.
enum class State : std::uint8_t {
	Live,   ///< Every answer is as of now.
	Behind, ///< Answers may be old: it is connecting, or catching up.
	Offline ///< The server can't be reached, or refuses to go on: the last answers stay.
};

/// The name of a state. @param state It. @return `live`, `behind` or `offline`.
[[nodiscard]] std::string_view nameOf(State state) noexcept;

/// The address of a server's live binding.
/// @param server The server's address: `https://shop.example`.
/// @return `wss://shop.example/live`; `ws://` for `http://`.
[[nodiscard]] std::string liveAddress(std::string_view server);

/// What a connection is made with.
struct Options {
	std::string address;  ///< Where it connects: liveAddress().
	std::string client;   ///< Which client of the app it is: `guest`.
	std::string contract; ///< The commit of the contract the client was made with, or "".
	std::string role{};   ///< The role that contract is for, or "": a newer one is asked for by it.
	std::string device;   ///< `phone`, `tablet`, `desktop`, or "".
	std::string locale;   ///< The person's language, or "".

	/// What the client uses, asked at each hello: its hash is sent, and the list to a server that hasn't seen it. May
	/// be empty.
	std::function<Uses()> uses;
	/// Runs something later, on the main thread: the wait in milliseconds, and what to run. Needed.
	std::function<void(int, std::function<void()>)> later;
	/// A number from 0 to 1, by chance: it spreads out the clients that come back at once. Needed.
	std::function<double()> chance;
	/// A key nobody has used, for a command. Needed.
	std::function<std::string()> key;

	int firstWait = 500;      ///< The wait before the first try again, in milliseconds; doubled each time.
	int longestWait = 30000;  ///< The longest wait between two tries.
	int answerWithin = 20000; ///< A call unanswered this long means the wire is dead: it connects again.
};

/// What a connection tells its host, on the main thread. Each may be empty.
struct Told {
	std::function<void()> changed; ///< Its state, viewer, refusal or waiting commands changed.
	std::function<void(const std::string& session)> session; ///< The session to keep; "" forgets it.
	/// The server gives another contract than the client holds: the host checks what it uses against it, and calls
	/// take() to go on with it. If it doesn't, the client goes on with the one it holds. Empty: it is never asked for.
	/// @p contract is data from a server, not checked yet; @p known says whether the server still answers as the
	/// contract the client holds says: if not, it answers as this one whether it is taken or not.
	std::function<void(const json& contract, bool known)> contract{};
};

/// What a client watches: a query, with its arguments and the part of its answer it wants.
struct Ask {
	std::string query; ///< Its name.
	json with;         ///< Its arguments, or null.
	json pull;         ///< The part of the answer, or null for all.
	/// Whether two ask for the same. @param other Another one. @return true if they do.
	bool operator==(const Ask& other) const = default;
};

/// What a command answered.
using Outcome = std::variant<Result, Refusal>;

/// One client's connection to one server.
///
/// Watches outlive the wire: when it is lost they keep their last answers, and when it is back each asks for what
/// changed `since` the version it has. Commands wait in order, each with its key, and are sent again with the same key
/// if the wire was lost before they were answered, so the server does each once.
///
/// A server that changes while it runs says so. The client asks for its new contract, and goes on with it on the same
/// wire (take()): each query is asked again a few at a time, keeping its last answer and, until then, its old form.
/// A client that comes back to a server that no longer knows its contract asks nothing before it has seen the new one.
///
/// Main thread only: the Network calls its handlers there. A handler may call back into the connection; it must not
/// destroy it. Invariants: what a server sends is only ever read as data; every answer, patch and queue is bounded
/// (Limits). Destroying it closes the socket and tells nobody.
class Connection {
public:
	/// What one connection may hold.
	struct Limits {
		static constexpr std::size_t watches = 256;                      ///< Queries and topics at once.
		static constexpr std::size_t waiting = 256;                      ///< Commands not answered yet.
		static constexpr std::size_t sent = 16;                          ///< Commands on the wire at once.
		static constexpr std::size_t keptBytes = std::size_t{16} << 20U; ///< Answers kept of queries no longer watched.
		static constexpr std::size_t kept = 64;                          ///< How many of them.
		static constexpr std::size_t patchedBytes = std::size_t{32} << 20U; ///< Patches before the whole is asked.
	};

	/// A connection, not open yet.
	/// @param network The network; outlives it.
	/// @param options What it is made with.
	/// @param told Whom it tells.
	Connection(network::Network& network, Options options, Told told);
	~Connection();
	Connection(const Connection&) = delete;
	Connection& operator=(const Connection&) = delete;
	Connection(Connection&&) = delete;
	Connection& operator=(Connection&&) = delete;

	/// Connects, and keeps connected.
	void open();
	/// Uses a code, a token or a session from now on, and connects with it.
	/// @param way `code`, `token` or `session`.
	/// @param secret It.
	void signIn(std::string way, std::string secret);
	/// Ends the session here and on the server, and forgets every answer.
	void signOut();

	/// Watches a query.
	/// @param ask What to watch.
	/// @param told Told each time its answer() or refusal() is another. Never called from inside watch().
	/// @return Its number, or 0 if there are too many. An answer kept from before can be read at once.
	[[nodiscard]] std::uint64_t watch(Ask ask, std::function<void()> told);
	/// Hears a topic.
	/// @param topic Its name.
	/// @param told Is given what each event says.
	/// @return Its number, or 0 if there are too many.
	[[nodiscard]] std::uint64_t hear(std::string topic, std::function<void(const json&)> told);
	/// Stops watching or hearing. @param id What watch() or hear() gave.
	void stop(std::uint64_t id);
	/// The last answer of a watch. @param id The watch. @return It, or nullptr while there is none.
	[[nodiscard]] const json* answer(std::uint64_t id) const;
	/// Why a watch has no answer. @param id The watch. @return It, or nullptr.
	[[nodiscard]] const Refusal* refusal(std::uint64_t id) const;

	/// Runs a command, now or when the wire is back.
	/// @param command Its name.
	/// @param with Its arguments.
	/// @param told Given the answer once; never from inside run().
	/// @return Its number, or 0 if too many wait.
	std::uint64_t run(std::string command, json with, std::function<void(const Outcome&)> told);
	/// Takes back a command. @param token What its Result gave as `undo`. @param told Given the answer.
	/// @return Its number, or 0 if too many wait.
	std::uint64_t undo(std::string token, std::function<void(const Outcome&)> told);
	/// Forgets a command nobody waits for any more: one not sent yet is never sent. @param id Its number.
	void forget(std::uint64_t id);

	/// Goes on with another contract: the queries are asked again as it says, while their last answers stay. Nothing
	/// else is lost: commands go on, and topics are heard. Without a wire, the next one begins with it.
	/// @param commit The contract's commit.
	void take(std::string commit);

	/// How fresh what it shows is. @return The state.
	[[nodiscard]] State state() const noexcept { return state_; }
	/// Whether the server needs another code or token before it goes on. @return Whether it does.
	[[nodiscard]] bool signedOut() const noexcept { return signedOut_; }
	/// Who the server says this is. @return `{"id", "roles", ...}`, or null before it said.
	[[nodiscard]] const json& viewer() const noexcept { return viewer_; }
	/// The commit of the contract the server gives now. @return It, or "".
	[[nodiscard]] const std::string& contract() const noexcept { return contract_; }
	/// What the server refused last, for the connection itself. @return It, or std::nullopt.
	[[nodiscard]] const std::optional<Refusal>& refused() const noexcept { return refused_; }
	/// The commands not answered yet. @return How many.
	[[nodiscard]] std::size_t waiting() const noexcept { return calls_.size(); }

private:
	/// A query watched, or a topic heard.
	struct Watch {
		Ask ask;                                   ///< The query; for a topic, its name.
		bool topic = false;                        ///< A topic.
		bool again = false;                        ///< Asked again as another contract says: its answer still holds.
		std::optional<json> value;                 ///< The last answer.
		std::optional<std::uint64_t> version;      ///< Its version; none until the answer is whole.
		std::size_t bytes = 0;                     ///< What the answer cost to send, its patches too.
		std::optional<Refusal> refused;            ///< Why there is none.
		std::function<void()> changed;             ///< See watch().
		std::function<void(const json&)> happened; ///< See hear().
	};
	/// A command that isn't answered yet.
	struct Call {
		std::uint64_t id = 0;                     ///< Its number.
		std::string text;                         ///< The message, its key in it: sent again as it is.
		std::function<void(const Outcome&)> told; ///< Who waits.
		bool sent = false;                        ///< On the wire that is open now.
	};
	/// An answer of a query no longer watched.
	struct Kept {
		Ask ask;                   ///< The query.
		json value;                ///< Its last answer.
		std::uint64_t version = 0; ///< Its version.
		std::size_t bytes = 0;     ///< What it cost.
	};

	/* The wire (Connection.cpp) */
	/// Opens a socket to the server, and says who is there once it is open.
	void connect();
	/// The socket is open: it says `hello`.
	void opened();
	/// Reads a message, and does what it says. One that can't be read closes the wire. @param text It.
	void received(const std::string& text);
	/// The server took the hello: watches are asked again, and waiting commands go. @param welcome What it said.
	void welcomed(const Welcome& welcome);
	/// Keeps the session that a welcome gave, in place of the code it was given for. @param session It, or "".
	void keepSession(const std::string& session);
	/// Forgets what the last person read and what they had left to send: nothing of theirs is shown to another, or done
	/// as another. @param why What the callers of the waiting commands are told. @return Whether the connection is
	/// still there.
	bool forgetPerson(const std::string& why);
	/// The server refused the connection itself. @param refusal Why.
	void refusedAll(Refusal refusal);
	/// The wire is gone: what waits for it waits, and it connects again after a wait that grows.
	void lost();
	/// Closes the socket, without telling anyone.
	/// @param linger How long what was said last has to leave, in milliseconds.
	void drop(int linger = 0);
	/// Connects again after a wait. @param soon Without waiting longer than the first time.
	void retry(bool soon);
	/// Sends a message on the open wire. @param text It.
	void say(const std::string& text);
	/// Works out the state, and tells the host if anything it shows changed.
	void settle();

	/* Another contract (Taking.cpp) */
	/// Asks for the contract the server gives now, once on a wire. @param commit Its commit.
	void seek(const std::string& commit);
	/// The server says that there is another contract, or gives the one that was asked for. @param offer It.
	void offered(const Offer& offer);
	/// Nothing came of asking for the contract, or it was seen: what waited for it goes on.
	void sought();
	/// Asks again the queries that still have their old form, as many as may be under way.
	void refresh();

	/* What goes over it (Calls.cpp) */
	/// Asks for every watch, and sends the commands that may go.
	void begin();
	/// Asks the server for a watch. @param id Its number. @param watch It.
	void ask(std::uint64_t id, const Watch& watch);
	/// Sends the commands that may go. In order, at most Limits::sent at once.
	void send();
	/// Takes a watch's whole answer. @param result It. @param bytes What its message cost.
	void answered(Result&& result, std::size_t bytes);
	/// Applies a patch to a watch's answer, or asks for the whole again. @param change It. @param bytes Its message's
	/// cost.
	void changed(const Changed& change, std::size_t bytes);
	/// The server refused a watch or a command. @param id Its number. @param refusal Why.
	void refusedCall(std::uint64_t id, Refusal refusal);
	/// Ends a command: its caller is told. @param id Its number. @param outcome The answer. @return Whether it waited.
	bool finish(std::uint64_t id, const Outcome& outcome);
	/// Adds a command. @param message Its message, without its number and key. @param told Who waits. @return Its
	/// number.
	std::uint64_t add(json message, std::function<void(const Outcome&)> told);
	/// Keeps the answer of a watch that ends. @param watch It.
	void keep(Watch watch);
	/// Watches that a call is answered in time, else the wire is taken for dead. @param id The call.
	void expect(std::uint64_t id);

	network::Network& network_;                  ///< See the constructor.
	Options options_;                            ///< See the constructor.
	Told told_;                                  ///< See the constructor.
	std::unique_ptr<network::WebSocket> socket_; ///< The wire, while there is one.
	std::uint64_t wire_ = 0;                     ///< Which wire it is: a handler of an older one does nothing.
	bool ready_ = false;                         ///< Welcomed on this wire.
	bool wanted_ = false;                        ///< open() was called.
	bool signedOut_ = false;                     ///< See signedOut().
	Uses uses_;                                  ///< What the last hello said the client uses.
	int attempts_ = 0;                           ///< Tries since it was last welcomed.
	State state_ = State::Behind;                ///< See state().
	bool failed_ = false;                        ///< The last try didn't reach the server.
	std::string way_;                            ///< How it signs in: `code`, `token` or "".
	std::string secret_;                         ///< With what.
	std::string session_;                        ///< The session it was given, or "".
	json viewer_;                                ///< See viewer().
	json person_;                                ///< Whose answers these are: the last viewer's id, or null.
	std::string contract_;                       ///< See contract().
	std::optional<Refusal> refused_;             ///< See refused().
	std::uint64_t next_ = 1;                     ///< The next number.
	std::uint64_t seeking_ = 0;                  ///< The question for a contract that isn't answered yet, or 0.
	std::string sought_;                         ///< The commit last asked for on this wire.
	bool held_ = false;                          ///< Nothing is asked until the contract has been seen.
	std::deque<std::uint64_t> again_;            ///< Watches to ask again as the contract that was taken says.
	std::uint64_t caughtUp_ = 0; ///< Watches from this number on are new: waiting for them isn't being behind.
	std::map<std::uint64_t, Watch> watches_;                     ///< By number.
	std::set<std::uint64_t> asked_;                              ///< Asked and not answered on this wire.
	std::deque<Call> calls_;                                     ///< In the order they were run.
	std::deque<Kept> kept_;                                      ///< The most recent first.
	std::shared_ptr<bool> alive_ = std::make_shared<bool>(true); ///< Work for later does nothing once it is gone.
};

} // namespace affresco::remote
