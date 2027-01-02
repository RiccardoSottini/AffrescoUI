#pragma once

/// @file
/// Server's loop: one thread that waits for every connection, reads and writes what is ready, and never runs a
/// handler. What handlers and their sockets have to say comes back through its Mailbox.

#include "Gate.hpp"
#include "Mailbox.hpp"
#include "Pool.hpp"
#include "Sockets.hpp"
#include "affresco/http/Server.hpp"

#include <affresco/net/AddressRate.hpp>
#include <affresco/net/WebSocketFrames.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace affresco::http {

/// See Server. Its methods run on its thread unless they say otherwise.
class Server::Loop {
public:
	/// Listens, and starts the threads.
	/// @param routes See Server.
	/// @param options See Server.
	Loop(std::shared_ptr<const Router> routes, ServerOptions options);
	/// Stops the threads, then ends the connections.
	~Loop();
	Loop(const Loop&) = delete;
	Loop& operator=(const Loop&) = delete;
	Loop(Loop&&) = delete;
	Loop& operator=(Loop&&) = delete;

	/// See Server::setRoutes(). From any thread.
	/// @param routes They.
	void setRoutes(std::shared_ptr<const Router> routes);
	/// See Server::drain(). From any thread but this one's and the handlers'.
	/// @param most The longest wait.
	/// @return Whether everything had ended.
	bool drain(std::chrono::milliseconds most);
	/// See Server::port(). From any thread.
	/// @return It.
	[[nodiscard]] std::uint16_t port() const noexcept { return port_; }
	/// See Server::connections(). From any thread.
	/// @return The count.
	[[nodiscard]] std::size_t connections() const noexcept { return count_; }
	/// See Server::url(). From any thread.
	/// @return It.
	[[nodiscard]] const std::string& url() const noexcept { return gate_.url(); }

private:
	using Clock = std::chrono::steady_clock; ///< For deadlines.

	/// A request that is being answered.
	struct Exchange {
		std::shared_ptr<const Router> routes; ///< Keeps the route.
		Router::Match match;                  ///< The route, and the path's parameters.
		Client client;                        ///< Whom it comes from.
		std::vector<Header> cross;            ///< Headers of the engine's for its answer.
		std::string knownTags;                ///< If-None-Match.
		std::string protocols;                ///< Sec-WebSocket-Protocol.
		bool head = false;                    ///< Whether it is a HEAD: its answer has no body.
		bool keepAlive = true;                ///< Whether another request may follow.
	};
	/// What serves a socket or a stream, once it says so. Used by its strand only.
	struct Told {
		SocketEvents events; ///< A stream has `closed` only.
	};
	/// What a connection has once it is a socket or a stream.
	struct Live {
		std::shared_ptr<Outbox> outbox;                        ///< What is to be sent.
		std::shared_ptr<Strand> strand;                        ///< Runs what is told.
		std::shared_ptr<Told> told = std::make_shared<Told>(); ///< Whom.
		std::optional<net::FrameReader> frames;                ///< A socket's.
		Clock::time_point heard;                               ///< When the peer last sent something.
		bool quiet = true;                                     ///< Nothing was sent since the last heartbeat.
		bool paused = false;                                   ///< Not read: too many messages wait.
		bool ending = false;                                   ///< The peer closed it, or broke the protocol.
		bool last = false;                                     ///< Nothing follows what is being sent.
		bool closed = false;                                   ///< It was told that it closed.
	};
	/// Some bytes on their way out.
	struct Piece {
		std::string own;                           ///< They, or empty when they are shared.
		std::shared_ptr<const std::string> shared; ///< A body that others send too.
		/// The bytes.
		/// @return They.
		[[nodiscard]] std::string_view bytes() const noexcept { return shared ? *shared : own; }
	};
	/// A connection.
	struct Connection {
		/// What it is doing.
		enum class Phase : std::uint8_t {
			Reading,   ///< Waits for a request, or reads one.
			Handling,  ///< A handler runs: nothing is read, so a client can't send ahead without end.
			Answering, ///< Sends an answer.
			Socket,    ///< Is a WebSocket.
			Stream,    ///< Is an event stream.
			Ending     ///< Sent its last: waits for the peer to have read it.
		};
		std::uint64_t id = 0;                  ///< Its name for the mailbox.
		NativeSocket socket;                   ///< It.
		std::string address;                   ///< The peer's.
		std::string counted; ///< The address it is counted by; empty for the entry's, until it stays open.
		Poller::Slot slot = Poller::none;      ///< Its place in the wait.
		Phase phase = Phase::Reading;          ///< See Phase.
		bool begun = false;                    ///< A byte of the request came.
		std::size_t served = 0;                ///< Requests so far.
		std::unique_ptr<RequestReader> reader; ///< Null once it is a socket or a stream.
		std::shared_ptr<Exchange> exchange;    ///< The request being answered.
		std::unique_ptr<Live> live;            ///< A socket's or a stream's.
		std::vector<Piece> output;             ///< Bytes to send: those before `at` have left.
		std::size_t at = 0;                    ///< See output.
		std::size_t sent = 0;                  ///< How much of output[at] has left.
		std::size_t sentSince = 0;             ///< Bytes that left since sendBy was set.
		Clock::time_point sendBy{};            ///< When some of the output must have left.
		Clock::time_point deadline{};          ///< When its phase is over, or the next heartbeat.

		/// Whether there are bytes to send.
		/// @return true if so.
		[[nodiscard]] bool pending() const noexcept { return at < output.size(); }
	};
	using Phase = Connection::Phase; ///< Short for it.
	/// What to do with a connection next.
	enum class Step : std::uint8_t {
		Again, ///< Look at it again.
		Wait,  ///< Wait for the peer, or for a handler.
		Drop   ///< Close it.
	};
	class SocketHandle; ///< What a handler holds of a socket (Live.cpp).
	class StreamHandle; ///< What a handler holds of a stream (Live.cpp).

	/* The thread (Loop.cpp) */

	/// Runs until the destructor.
	void run();
	/// Waits until something can be done or is due.
	/// @param ready Gets the connections that can go on.
	void wait(std::vector<Poller::Ready>& ready);
	/// Goes on with what can: the listener, or a connection that is still there.
	/// @param one Which, and whether it can be read.
	void goOn(const Poller::Ready& one);
	/// Takes the connections that wait.
	void acceptAll();
	/// Whether there is room for another connection.
	/// @param counted Whom it is counted by; empty for the entry.
	/// @return true if so; it is counted then.
	bool enter(const std::string& counted);
	/// Counts one of the entry's connections by whom its request comes from, as it is about to stay open: an entry
	/// keeps connections of its own, but one that stays is its client's. @param connection It.
	/// @return Whether its client may have another.
	bool countLive(Connection& connection);
	/// Reads what a connection has, and goes on with it.
	/// @param connection It.
	void readFrom(Connection& connection);
	/// Goes on with a connection until it has to wait; it may be gone after.
	/// @param connection It.
	void pump(Connection& connection);
	/// Sends what fits now.
	/// @param connection Its.
	/// @return false if the connection broke.
	bool write(Connection& connection);
	/// Adds bytes to send.
	/// @param connection Whose.
	/// @param piece The bytes.
	void push(Connection& connection, Piece piece);
	/// Says that nothing more is sent, and waits for the peer to read what was.
	/// @param connection Its.
	void end(Connection& connection);
	/// Closes a connection; it is gone after.
	/// @param connection It.
	void drop(Connection& connection);
	/// Says what is waited for on a socket.
	/// @param slot Its place. @param handle It. @param id Whose. @param wanted What.
	void watch(Poller::Slot& slot, Handle handle, std::uint64_t id, Poller::Wanted wanted);
	/// Waits for what a connection needs now.
	/// @param connection It.
	void rearm(Connection& connection);
	/// Sets when a connection's phase is over.
	/// @param connection Its. @param wait How long from now.
	void waitAtMost(Connection& connection, std::chrono::milliseconds wait);
	/// Handles the connections whose time is over.
	void sweep();
	/// Handles one.
	/// @param connection It; it may be gone after.
	void expire(Connection& connection);
	/// Begins to stop politely.
	void beginDrain();
	/// The connection of a name.
	/// @param id The name.
	/// @return It, or nullptr if it is gone.
	[[nodiscard]] Connection* find(std::uint64_t id) const;

	/* Requests (Requests.cpp) */

	/// Goes on with a connection's request.
	/// @param connection Its.
	/// @return What to do next.
	Step readRequest(Connection& connection);
	/// A request's head was read: answers it at once, or lets its body come.
	/// @param connection Its.
	/// @return What to do next.
	Step asked(Connection& connection);
	/// Answers a request that needs no handler: it isn't for this server, there is no such route, or it may not.
	/// @param request The request. @param exchange Receives its route.
	/// @return The answer; nothing when its route's handler is to be asked.
	std::optional<Answer> decide(const Request& request, Exchange& exchange);
	/// Gives a whole request to its handler.
	/// @param connection Its.
	/// @return What to do next.
	Step dispatch(Connection& connection);
	/// Runs a route's handler, and checks what it answers. On a handler's thread.
	/// @param exchange The request's.
	/// @param call What the handler sees.
	/// @return An answer that can be sent.
	[[nodiscard]] Answer answerOf(const Exchange& exchange, const Call& call) const;
	/// The same for a request for a WebSocket. On a handler's thread.
	/// @param exchange The request's.
	/// @param call What the handler sees.
	/// @return An admission that can be sent.
	[[nodiscard]] Admission admissionOf(const Exchange& exchange, const Call& call) const;
	/// Sends an answer.
	/// @param connection Whose. @param answer The answer.
	void respond(Connection& connection, const Answer& answer);

	/* Sockets and streams (Live.cpp) */

	/// Makes a connection a stream.
	/// @param connection It. @param open Answer::stream.
	void openStream(Connection& connection, std::function<StreamEvents(std::shared_ptr<EventStream>)> open);
	/// Makes a connection a WebSocket, or refuses it.
	/// @param connection It. @param admission What the handler said. @param key The request's key.
	void openSocket(Connection& connection, Admission admission, const std::string& key);
	/// Gives a connection what a socket or a stream has.
	/// @param connection It.
	/// @param phase Which it is.
	/// @return What.
	Live& makeLive(Connection& connection, Phase phase);
	/// Reads the frames that came.
	/// @param connection A socket.
	void readFrames(Connection& connection);
	/// Handles one.
	/// @param connection The socket. @param event The frame.
	void handle(Connection& connection, net::FrameEvent& event);
	/// Takes what a socket or a stream has to send.
	/// @param id Whose.
	void flush(std::uint64_t id);
	/// A heartbeat is due.
	/// @param connection A socket or a stream.
	/// @return false if the peer has been silent too long.
	bool beat(Connection& connection);
	/// Tells whoever serves a socket or a stream that it closed.
	/// @param connection It.
	static void tellClosed(Connection& connection);

	ServerOptions options_;                 ///< See Server.
	std::chrono::milliseconds heartbeat_{}; ///< Limits::heartbeat, within the entry's idle time.
	std::chrono::milliseconds idleTime_{};  ///< Limits::idleTime, past the entry's.
	NativeSocket listener_;                 ///< The listening socket.
	std::uint16_t port_ = 0;                ///< See port().
	Gate gate_;                             ///< Who may ask what.
	net::AddressRate rate_;                 ///< Requests by address.
	Route ready_;                           ///< /readyz.
	std::shared_ptr<Mailbox> mailbox_ = std::make_shared<Mailbox>(); ///< From other threads.
	std::mutex routesMutex_;                                         ///< Guards routes_.
	std::shared_ptr<const Router> routes_;                           ///< See Server.
	std::atomic<std::size_t> count_{0};                              ///< See connections().
	std::atomic<std::size_t> waiting_{0};                            ///< Requests no handler took yet.
	std::atomic<bool> stopping_{false};                              ///< The destructor runs.
	std::atomic<bool> draining_{false};                              ///< drain() was called: nothing more is taken.
	Poller poller_;                                                  ///< The wait.
	Poller::Slot mailboxSlot_ = Poller::none;                        ///< The mailbox's place in it.
	Poller::Slot listenerSlot_ = Poller::none;                       ///< The listener's.
	std::uint64_t nextId_ = 2;             ///< The next connection's; 0 is the mailbox and 1 the listener.
	Clock::time_point now_ = Clock::now(); ///< The time, as this turn of the loop began.
	Clock::time_point soonest_ = Clock::time_point::max();     ///< No deadline is before it.
	Clock::time_point acceptAgain_ = Clock::time_point::max(); ///< When the listener is waited for again.
	std::unordered_map<std::uint64_t, std::unique_ptr<Connection>> connections_; ///< By name.
	std::unordered_map<std::string, std::size_t> byAddress_;                     ///< Those of each address.
	std::vector<char> buffer_;                                                   ///< What reads go into.
	Pool pool_;                                                                  ///< Handlers run on it.
	std::thread thread_; ///< Runs run(). Last: it uses everything above.
};

} // namespace affresco::http
