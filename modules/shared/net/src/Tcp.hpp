#pragma once

/// @file
/// Plain TCP for the WebSocket server (and the tests' local servers): a listener and its connections, with
/// every wait bounded by a timeout and ended by close() from another thread. What differs between POSIX and Winsock
/// is in one block of Tcp.cpp ("The platform").

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::net::tcp {

/// A socket's handle: an int on POSIX, a SOCKET on Windows.
using Handle = std::intptr_t;

/// What receive() found.
enum class Received {
	Data,     ///< Bytes were read.
	Closed,   ///< The peer closed its side.
	TimedOut, ///< Nothing came before the timeout.
	Failed,   ///< An error, or close() was called.
};

/// One connection. Thread-safe: one thread reads, another writes, any thread may close().
class Connection {
public:
	/// Takes a connected socket.
	/// @param handle The socket.
	/// @param peer Its address, e.g. "127.0.0.1".
	Connection(Handle handle, std::string peer) noexcept : handle_(handle), peer_(std::move(peer)) {}
	/// Closes the socket.
	~Connection();
	Connection(const Connection&) = delete;
	Connection& operator=(const Connection&) = delete;
	Connection(Connection&&) = delete;
	Connection& operator=(Connection&&) = delete;

	/// Connects to a host's port (the tests' clients).
	/// @param host A name or an address, e.g. "127.0.0.1".
	/// @param port The port.
	/// @return The connection, or nullptr.
	[[nodiscard]] static std::unique_ptr<Connection> open(const std::string& host, std::uint16_t port);
	/// Connects to an address, waiting at most a timeout.
	/// @param address An IP address, not a name.
	/// @param port The port.
	/// @param timeout The longest wait.
	/// @param cancelled Ends the wait once it is true (looked at within the poll slice).
	/// @return The connection, or nullptr.
	[[nodiscard]] static std::unique_ptr<Connection> open(const std::string& address, std::uint16_t port,
	                                                      std::chrono::milliseconds timeout,
	                                                      const std::atomic<bool>& cancelled);

	/// Waits for bytes, at most a timeout.
	/// @param into Receives them (appended), at most 64 KiB at a time.
	/// @param timeout The longest wait.
	/// @return What happened.
	[[nodiscard]] Received receive(std::string& into, std::chrono::milliseconds timeout);
	/// Sends every byte, waiting at most a timeout for room.
	/// @param bytes The bytes.
	/// @param timeout The longest the whole send may take.
	/// @return false on an error, a timeout or after close().
	[[nodiscard]] bool send(std::string_view bytes, std::chrono::milliseconds timeout);
	/// Ends the connection: waits in receive() and send() return at once (within their poll slice), and so does
	/// a send the system blocks in. What was sent before still reaches the peer; the socket closes in the destructor.
	void close() noexcept;
	/// Makes this connection's waits wake seldom, for one that is quiet most of its life. close() still ends them at
	/// once where the system wakes a wait on a socket that was shut down (POSIX); elsewhere nothing changes. Call it
	/// before the connection's threads start waiting.
	void waitQuietly() noexcept;
	/// The peer's address, without its port.
	[[nodiscard]] const std::string& peer() const noexcept { return peer_; }

private:
	/// Waits until the socket can be read or written, in short slices that notice close().
	/// @param write Whether to wait for room to write.
	/// @param timeout The longest wait.
	/// @return 1 when ready, 0 on a timeout, -1 on an error or after close().
	int wait(bool write, std::chrono::milliseconds timeout);

	Handle handle_;                   ///< The socket.
	std::string peer_;                ///< See peer().
	std::atomic<bool> closed_{false}; ///< close() was called.
	std::chrono::milliseconds slice_{100}; ///< The longest one poll waits before looking at close() again.
	/// What receive() reads into, made on its first call and not zero-filled (each read writes what it
	/// returns), so a connection that only sends never pays for it. Used only by the thread that receives.
	std::unique_ptr<char[]> received_; // NOLINT(*-avoid-c-arrays): a buffer for the system to fill
};

/// A listening socket. accept() runs on one thread; close() may come from any.
class Listener {
public:
	/// Listens on an address.
	/// @param host "127.0.0.1", "::1", "0.0.0.0" or "::" (an address, not a name).
	/// @param port The port, or 0 for any free one (see port()).
	/// @param error Receives why it failed.
	/// @return The listener, or nullptr.
	[[nodiscard]] static std::unique_ptr<Listener> open(const std::string& host, std::uint16_t port,
	                                                    std::string& error);
	/// Takes a listening socket.
	/// @param handle The socket.
	/// @param port The port it listens on.
	Listener(Handle handle, std::uint16_t port) noexcept : handle_(handle), port_(port) {}
	/// Closes the socket.
	~Listener();
	Listener(const Listener&) = delete;
	Listener& operator=(const Listener&) = delete;
	Listener(Listener&&) = delete;
	Listener& operator=(Listener&&) = delete;

	/// Waits for the next connection, until close().
	/// @return It, or nullptr once closed or on an error that lasts.
	[[nodiscard]] std::unique_ptr<Connection> accept();
	/// Ends accept() (within its poll slice), now or at its next call.
	void close() noexcept { closed_ = true; }
	/// The port it listens on.
	[[nodiscard]] std::uint16_t port() const noexcept { return port_; }
	/// The socket.
	[[nodiscard]] Handle handle() const noexcept { return handle_; }

private:
	Handle handle_;                   ///< The socket.
	std::uint16_t port_;              ///< See port().
	std::atomic<bool> closed_{false}; ///< close() was called.
};

/// Several listening sockets at one port, waited on together by one thread that sleeps until something comes: no
/// polling slices, so a server nobody connects to costs no CPU. accept() runs on one thread, everything else on any.
class Listeners {
public:
	/// Starts with none.
	/// @param error Receives why it failed.
	/// @return It, or nullptr.
	[[nodiscard]] static std::unique_ptr<Listeners> open(std::string& error);
	/// Takes the socket that wakes accept().
	/// @param waker A UDP socket on the loopback, connected to itself.
	explicit Listeners(Handle waker) noexcept : waker_(waker) {}
	/// Closes the sockets.
	~Listeners();
	Listeners(const Listeners&) = delete;
	Listeners& operator=(const Listeners&) = delete;
	Listeners(Listeners&&) = delete;
	Listeners& operator=(Listeners&&) = delete;

	/// Listens on these addresses and no others: those already listened on go on, the rest stop.
	/// @param addresses The addresses (not names).
	/// @param port The port, or 0 for any free one, the same for all; once port() isn't 0, it is that one.
	/// @param error Receives why an address couldn't be listened on, if one couldn't.
	/// @return The addresses listened on now, in the order given.
	std::vector<std::string> listenOn(const std::vector<std::string>& addresses, std::uint16_t port,
	                                  std::string& error);
	/// Waits for the next connection, wake() or close().
	/// @return A connection, or nullptr after wake() or close(), or when one went away before it was accepted.
	[[nodiscard]] std::unique_ptr<Connection> accept();
	/// Makes accept() return, now or at its next call.
	void wake() const noexcept;
	/// Ends accept(), now and at every later call.
	void close() noexcept;
	/// Whether close() was called.
	[[nodiscard]] bool closed() const noexcept { return closed_; }
	/// The port, once an address is listened on; else 0.
	[[nodiscard]] std::uint16_t port() const noexcept { return port_; }

private:
	/// A listening socket and its address.
	struct Entry {
		std::string address;              ///< The address.
		std::shared_ptr<Listener> socket; ///< Closed once accept() no longer waits on it.
	};

	/// Accepts from a socket that is ready.
	/// @param socket The listening socket.
	/// @return The connection, or nullptr if it went away.
	[[nodiscard]] static std::unique_ptr<Connection> take(const Listener& socket);

	Handle waker_;                       ///< See the constructor.
	std::atomic<bool> closed_{false};    ///< close() was called.
	std::atomic<std::uint16_t> port_{0}; ///< See port().
	std::mutex mutex_;                   ///< Guards entries_.
	std::vector<Entry> entries_;         ///< What is listened on.
};

/// Splits "host:port" ("127.0.0.1:7420", "[::1]:7420").
/// @param address The address.
/// @return The host (without brackets) and the port, or nullopt.
[[nodiscard]] std::optional<std::pair<std::string, std::uint16_t>> splitAddress(std::string_view address);

} // namespace affresco::net::tcp
