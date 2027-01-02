#pragma once

/// @file
/// Sockets that never wait, and the one wait for all of them. What differs between POSIX and Winsock is in
/// Sockets.cpp.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::http {

/// A socket's handle: an int on POSIX, a SOCKET on Windows.
using Handle = std::intptr_t;
/// No socket.
inline constexpr Handle noHandle = -1;

/// Owns a socket, which never waits.
class NativeSocket {
public:
	/// Takes a socket.
	/// @param handle It, or noHandle.
	explicit NativeSocket(Handle handle = noHandle) noexcept : handle_(handle) {}
	/// Closes it.
	~NativeSocket() { reset(); }
	/// Takes another's.
	/// @param other The other, which has none after.
	NativeSocket(NativeSocket&& other) noexcept : handle_(other.handle_) { other.handle_ = noHandle; }
	/// Takes another's, after closing its own.
	/// @param other The other, which has none after.
	/// @return This.
	NativeSocket& operator=(NativeSocket&& other) noexcept;
	NativeSocket(const NativeSocket&) = delete;
	NativeSocket& operator=(const NativeSocket&) = delete;

	/// Closes it.
	void reset() noexcept;
	/// Whether there is one.
	/// @return true if so.
	[[nodiscard]] explicit operator bool() const noexcept { return handle_ != noHandle; }
	/// The handle.
	/// @return It.
	[[nodiscard]] Handle handle() const noexcept { return handle_; }

	/// Listens on an address.
	/// @param host An IP address, not a name.
	/// @param port The port, or 0 for any free one.
	/// @param error Receives why it failed.
	/// @return The socket; none if it failed.
	[[nodiscard]] static NativeSocket listenOn(const std::string& host, std::uint16_t port, std::string& error);
	/// The port it is bound to.
	/// @return It.
	[[nodiscard]] std::uint16_t port() const;
	/// Takes the next connection.
	/// @param address Receives the peer's address, without its port.
	/// @param failed Set when there are too many open files for now, or another error that isn't the peer's.
	/// @return It; none if there is none now.
	[[nodiscard]] NativeSocket accept(std::string& address, bool& failed) const;

	/// Reads what is there.
	/// @param into The buffer.
	/// @param size Its size.
	/// @return How many bytes; 0 if nothing is there now, -1 if the peer closed or the connection broke.
	[[nodiscard]] std::ptrdiff_t read(char* into, std::size_t size) const;
	/// Sends what fits now.
	/// @param bytes The bytes.
	/// @return How many were taken; 0 if none fit now, -1 if the connection broke.
	[[nodiscard]] std::ptrdiff_t write(std::string_view bytes) const;
	/// Says that nothing more will be sent; what the peer sends still arrives.
	void finishWriting() const noexcept;

private:
	Handle handle_; ///< See handle().
};

/// Wakes a Poller from another thread: a byte sent to a socket of its own, which works the same on every system.
class Waker {
public:
	/// Makes the socket.
	/// @throws std::runtime_error If the system refuses it.
	Waker();
	/// Wakes the wait, now or the next one.
	void wake() const noexcept;
	/// Takes every wake so far.
	void clear() const noexcept;
	/// The handle to wait on.
	/// @return It.
	[[nodiscard]] Handle handle() const noexcept { return socket_.handle(); }

private:
	NativeSocket socket_; ///< UDP, on the loopback, connected to itself.
};

/// Waits for many sockets at once: with kqueue or epoll where the system has one, whose wait costs nothing for the
/// quiet ones, else with poll or WSAPoll (Poller.cpp).
class Poller {
public:
	/// What is waited for.
	struct Wanted {
		bool read = false;  ///< Bytes to read, or the peer's end.
		bool write = false; ///< Room to write.
	};
	/// A socket that is ready.
	struct Ready {
		std::uint64_t id = 0; ///< Whose it is.
		bool read = false;    ///< There is something to read, or its end.
		bool write = false;   ///< There is room to write, or it broke.
	};
	/// Waits for none yet.
	/// @throws std::runtime_error If the system refuses it.
	Poller();
	~Poller();
	Poller(const Poller&) = delete;
	Poller& operator=(const Poller&) = delete;
	Poller(Poller&&) = delete;
	Poller& operator=(Poller&&) = delete;

	/// Where a socket is among those waited for, or what is waited for on it: the poller's own to read.
	using Slot = std::size_t;
	/// Of a socket that isn't waited for.
	static constexpr Slot none = static_cast<Slot>(-1);

	/// Says what is waited for on a socket.
	/// @param slot Its place, none at first.
	/// @param handle The socket.
	/// @param id Whose it is.
	/// @param wanted What; nothing takes it out.
	/// @return Whose socket took the place this one left, and must have its old slot now; nothing if none did.
	std::optional<std::uint64_t> want(Slot& slot, Handle handle, std::uint64_t id, Wanted wanted);
	/// Waits.
	/// @param most The longest wait; std::nullopt for as long as it takes.
	/// @param ready Receives the sockets that are ready.
	/// @return false on an error that lasts.
	bool wait(std::optional<std::chrono::milliseconds> most, std::vector<Ready>& ready);

private:
	struct System; ///< What the system waits with (Poller.cpp).

	std::unique_ptr<System> system_; ///< See System.
};

} // namespace affresco::http
