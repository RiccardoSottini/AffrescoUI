#pragma once

/// @file
/// The WebSocket under a device's end of the link: binary messages to a device server, over TCP natively and over the
/// browser's WebSocket in a page. It knows nothing of the protocol above it.

#include "affresco/core/Executor.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace affresco::net::device {

/// The longest a socket may take to open.
inline constexpr int openTimeoutSeconds = 10;
/// The most bytes received and not handled yet, or queued to be sent; past it, the socket closes.
inline constexpr std::size_t maxSocketBacklog = std::size_t{96} << 20;

/// What a socket tells, on the main thread. Nothing is told once the socket is destroyed; a handler may destroy it.
struct DeviceSocketEvents {
	std::function<void()> opened;                    ///< It is open.
	std::function<void(const std::string&)> message; ///< A binary message came.
	std::function<void(int)> closed; ///< It is over, once, with the WebSocket close code (1006 if none came).
};

/// A connection to a device server.
class DeviceSocket {
public:
	DeviceSocket() = default;
	DeviceSocket(const DeviceSocket&) = delete;
	DeviceSocket& operator=(const DeviceSocket&) = delete;
	DeviceSocket(DeviceSocket&&) = delete;
	DeviceSocket& operator=(DeviceSocket&&) = delete;
	/// Closes it.
	virtual ~DeviceSocket() = default;

	/// Sends a binary message, once open.
	/// @param bytes The message.
	/// @return false if it isn't open, or too much is waiting to be sent.
	[[nodiscard]] virtual bool send(std::string_view bytes) = 0;
	/// Closes it: no message is told any more, and `closed` follows.
	virtual void close() = 0;
};

/// Opens a connection. One that receives nothing for silenceLimit closes by itself.
/// @param executor Runs the events on the main thread; outlives the socket.
/// @param address The server's IPv4 address.
/// @param port Its port.
/// @param events Told what happens; never during a call.
[[nodiscard]] std::unique_ptr<DeviceSocket> openDeviceSocket(Executor& executor, const std::string& address,
                                                             std::uint16_t port, DeviceSocketEvents events);

} // namespace affresco::net::device
