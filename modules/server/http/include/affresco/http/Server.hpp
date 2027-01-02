#pragma once

/// @file
/// The listener: HTTP/1.1, WebSockets and event streams, for the routes it is given. One thread waits for every
/// connection, so an idle one costs little; handlers run on a few threads of their own.

#include "affresco/http/RequestReader.hpp"
#include "affresco/http/Router.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace affresco::http {

/// What a server takes. The defaults suit a small site behind one proxy.
struct Limits {
	RequestLimits request{};                          ///< How long a request may be.
	std::size_t connections = 16'384;                 ///< Connections open at once.
	std::size_t connectionsEach = 64;                 ///< Those of one address that isn't the entry's.
	double requestsPerSecond = 40.0;                  ///< Requests of one address, once its burst is used.
	double requestBurst = 200.0;                      ///< Requests one address may make at once.
	std::size_t requestsOnOne = 200;                  ///< Requests on one connection, which then closes.
	std::size_t bodyBytes = std::size_t{64} << 10;    ///< The longest body, where a route says nothing else.
	std::size_t messageBytes = std::size_t{64} << 10; ///< The longest WebSocket message; a longer one ends it.
	std::size_t messagesWaiting = 64;                 ///< Messages of a socket waiting for its handler; it isn't
	                                                  ///< read while there are more.
	std::size_t queuedBytes = std::size_t{4} << 20;   ///< Bytes a socket or a stream may have waiting to be sent;
	                                                  ///< with more it is cut.
	std::size_t requestsWaiting = 256;                ///< Requests waiting for a handler; more are told 503.
	std::chrono::milliseconds headTime{10'000};       ///< From a request's first byte to the end of its head.
	std::chrono::milliseconds bodyTime{20'000};       ///< From there to the end of its body.
	std::chrono::milliseconds idleTime{20'000};       ///< How long a connection may wait for its next request.
	std::chrono::milliseconds heartbeat{20'000};      ///< How often a quiet socket is pinged and a quiet stream
	                                                  ///< gets a comment; a socket silent for two and a half ends.
	std::chrono::milliseconds sendTime{20'000};       ///< How long 64 KiB may take to leave.
	std::chrono::milliseconds lingerTime{1'000};      ///< How long a connection that ends may take to read its end.
};

/// Where requests come in: what is between people and this process.
struct Entry {
	/// The address people open it at ("https://app.example.com"), through something that ends TLS. Empty: this
	/// computer's own addresses, over http.
	std::string url{};
	/// The addresses the entry speaks from, as "10.0.0.0/8" or "127.0.0.1": X-Forwarded-For is believed from them and
	/// from nobody else. Empty: it is never believed.
	std::vector<std::string> from{};
	/// How many proxies are in front, one behind another: the caller is the hops-th address of X-Forwarded-For from
	/// its end.
	std::size_t hops = 1;
	/// After how long a silence the entry cuts a connection; 0 if it doesn't. A heartbeat comes twice within it.
	std::chrono::milliseconds idle{0};
};

/// How a server listens.
struct ServerOptions {
	std::string listen = "127.0.0.1:7420"; ///< "host:port"; port 0 for any free one.
	bool allowRemote = false;              ///< Whether it may listen on another address than the loopback.
	Entry entry{};                         ///< See Entry.
	std::vector<std::string> hosts{};      ///< Other names it answers to ("api.example.com"), beside the entry's.
	/// Other websites whose pages may call it from a browser ("https://www.example.com"). A call from one never brings
	/// the session's cookie.
	std::vector<std::string> origins{};
	/// The name of the session's cookie; empty for none. A request that brings it and changes something must come from
	/// a page of the server's own, and only a route of the engine's reads or sets it.
	std::string sessionCookie{};
	std::size_t threads = 4; ///< The threads handlers run on.
	/// Says whether the server is ready for requests (GET /readyz), on the handlers' threads; empty: always. GET
	/// /healthz and /livez answer while the process is alive.
	std::function<bool()> ready{};
	Limits limits{}; ///< See Limits.
};

/// Listens on an address, and answers with the handlers of its routes.
class Server {
public:
	/// Listens.
	/// @param routes What it answers.
	/// @param options How it listens.
	/// @throws std::runtime_error If the address is malformed, isn't on the loopback without allowRemote, or can't be
	/// listened on, or an address of the options isn't one.
	Server(std::shared_ptr<const Router> routes, ServerOptions options);
	/// Ends every connection, after the handlers that run have returned. Nothing is told of what ends; drain() first
	/// for a polite end. No handler runs after it.
	~Server();
	Server(const Server&) = delete;
	Server& operator=(const Server&) = delete;
	Server(Server&&) = delete;
	Server& operator=(Server&&) = delete;

	/// Answers with other routes from the next request on. Requests under way, sockets and streams go on with theirs.
	/// @param routes They.
	void setRoutes(std::shared_ptr<const Router> routes);
	/// Stops politely: takes no new connection or request, closes each socket with 1001 (going away) and each stream
	/// after what it has to tell, and waits for the requests under way to be answered. Whoever has words of its own for
	/// its watchers sends them before, and makes `ready` say no before that, for a balancer to look elsewhere.
	/// @param most The longest wait.
	/// @return Whether everything had ended by then.
	bool drain(std::chrono::milliseconds most);

	/// The port it listens on.
	/// @return It.
	[[nodiscard]] std::uint16_t port() const noexcept;
	/// How many connections are open.
	/// @return The count.
	[[nodiscard]] std::size_t connections() const;
	/// The address to open it at.
	/// @return Entry::url, or the loopback's.
	[[nodiscard]] std::string url() const;

private:
	class Loop; ///< The connections, and the threads (src/Loop.hpp).

	std::unique_ptr<Loop> loop_; ///< See Loop.
};

} // namespace affresco::http
