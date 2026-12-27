#pragma once

/// @file
/// The web server a served app is behind: it listens, reads requests (HttpRequest.hpp), sends the answers its owner
/// gives, and turns a request into a WebSocket. It knows nothing of apps.

#include "HttpRequest.hpp"

#include <affresco/core/Channel.hpp>
#include <affresco/core/Executor.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace affresco::server {

/// What a WebListener takes. The defaults suit a small site behind one proxy.
struct WebLimits {
	std::size_t connections = 1024;                    ///< Connections open at once.
	std::size_t connectionsEach = 64;                  ///< Those of one address.
	double requestsPerSecond = 40.0;                   ///< Requests of one address, once its burst is used.
	double requestBurst = 200.0;                       ///< Requests one address may make at once.
	std::size_t requestsOnOne = 200;                   ///< Requests on one connection, which then closes.
	std::size_t messageBytes = std::size_t{256} << 10; ///< The longest message a page may send; a longer one ends it.
	std::size_t queuedBytes = std::size_t{32} << 20;   ///< Bytes a page may have waiting to be sent.
	std::chrono::milliseconds headTime{10'000};        ///< From a request's first byte to the end of its head and body.
	std::chrono::milliseconds idleTime{20'000};        ///< How long a connection may wait for its next request.
	std::chrono::milliseconds heartbeat{20'000}; ///< How often a quiet WebSocket is pinged; silent for two, it ends.
	std::chrono::milliseconds chunkTime{20'000}; ///< How long 64 KiB of an answer may take to leave.
};

/// Where it listens, and what people call it.
struct WebAddress {
	std::string listen = "127.0.0.1:7420"; ///< "host:port"; port 0 for any free one.
	bool allowRemote = false;              ///< Whether it may listen on another address than the loopback.

	/// The address people open it at ("https://app.example.com"), through a proxy that ends TLS and is the only one
	/// that can reach it: then a request's address is the one the proxy saw (X-Forwarded-For). Empty: this computer's
	/// own addresses, over http.
	std::string url{};
};

/// Whom a request comes from.
struct WebClient {
	std::string address{}; ///< As it is counted: an IPv6 address is its /64 network.
	bool secure = false;   ///< Whether people reach the server over TLS (WebAddress::url).
};

/// Whether a request for a WebSocket is let in.
struct WebAdmission {
	int status = 0;                      ///< 0 if it is, else the HTTP status of the refusal.
	std::optional<std::string> cookie{}; ///< A Set-Cookie to send with the answer.
	std::string pass{};                  ///< What opened() is given with the socket.
	std::size_t messageBytes = 0;        ///< The longest message on it; 0 for WebLimits::messageBytes.
};

/// What a WebListener asks its owner. The first two run on a connection's own thread, several at once: they must be
/// thread-safe, and may wait.
struct WebHandlers {
	/// Answers a request; one that isn't for this server (its Host or its Origin) never gets here.
	std::function<HttpAnswer(const HttpRequest& request, const std::string& body, const WebClient& client)> answer;
	/// Lets a WebSocket in, or not; its Origin is this server's.
	std::function<WebAdmission(const HttpRequest& request, const WebClient& client)> admit;
	/// Receives a WebSocket let in, on the executor's thread.
	std::function<void(std::unique_ptr<Channel> socket, std::string path, std::string pass, WebClient client)> opened;
};

/// Listens on an address and serves its owner's answers, each connection on a thread of its own.
class WebListener {
public:
	/// Listens.
	/// @param executor Delivers sockets and their messages; outlives this.
	/// @param address Where, and what people call it.
	/// @param handlers What it asks.
	/// @param limits What it takes.
	/// @throws std::runtime_error If the address is malformed, isn't on the loopback without allowRemote, or can't be
	/// listened on, or the URL isn't an https one (or http, on the loopback).
	WebListener(Executor& executor, WebAddress address, WebHandlers handlers, WebLimits limits = {});
	/// Stops listening and ends every connection but the WebSockets handed over.
	~WebListener();
	WebListener(const WebListener&) = delete;
	WebListener& operator=(const WebListener&) = delete;
	WebListener(WebListener&&) = delete;
	WebListener& operator=(WebListener&&) = delete;

	/// The port it listens on.
	/// @return It.
	[[nodiscard]] std::uint16_t port() const noexcept;
	/// How many connections are open, WebSockets included.
	/// @return The count.
	[[nodiscard]] std::size_t connections() const;
	/// The address to open it at.
	/// @return WebAddress::url, or the loopback's.
	[[nodiscard]] std::string url() const;

private:
	class State; ///< The listener and its connections (WebListener.cpp).

	std::shared_ptr<State> state_; ///< Shared with the acceptor's thread.
};

} // namespace affresco::server
