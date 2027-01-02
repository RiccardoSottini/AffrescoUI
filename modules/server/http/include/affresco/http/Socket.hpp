#pragma once

/// @file
/// WebSockets (RFC 6455) as whoever serves one sees them: a socket to send on, what is told of it, and whether a
/// request for one is let in.

#include "affresco/http/Answer.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::http {

/// An open WebSocket. Thread-safe; held by whoever serves it. Letting go of it doesn't close it.
class Socket {
public:
	virtual ~Socket() = default;
	/// Sends a text message. A reader too slow to take what waits for it is cut.
	/// @param message The message, as UTF-8.
	/// @return false if the socket has closed.
	virtual bool send(std::string_view message) = 0;
	/// Closes it, once what was sent has left.
	/// @param code The code of RFC 6455: 1000 (done), 1001 (going away), 1008 (against the rules), 1011 (failed).
	/// @param reason Why, for people; cut to 123 bytes.
	virtual void close(std::uint16_t code = 1000, std::string_view reason = {}) = 0;
	/// Whether it is open.
	/// @return true if so.
	[[nodiscard]] virtual bool open() const = 0;
};

/// What is told of a WebSocket: one call at a time, in order, on the handlers' threads. While a call runs the
/// messages that follow wait, and once enough wait the socket isn't read, so a caller can't outrun its server.
struct SocketEvents {
	std::function<void(const std::string& message)> message{}; ///< A whole text message.
	/// The socket has closed, whoever closed it. The last call. Not made when the server itself is destroyed.
	std::function<void()> closed{};
};

/// Whether a request for a WebSocket is let in, and who serves it.
struct Admission {
	int status = 0;                ///< 0 if it is, else the HTTP status of the refusal.
	std::vector<Cookie> cookies{}; ///< Cookies to set with the answer.
	std::string protocol{};        ///< The subprotocol chosen among those asked for; empty for none.
	std::size_t messageBytes = 0;  ///< The longest message on it; 0 for Limits::messageBytes.
	/// Called once, on the handlers' threads, when the socket is open and before its first message is told.
	std::function<SocketEvents(std::shared_ptr<Socket> socket)> open{};
};

} // namespace affresco::http
