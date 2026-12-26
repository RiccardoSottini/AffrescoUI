/// @file
/// Plain TCP connections and listeners. Waits poll the socket in short slices, so close() from another thread
/// ends them on every platform without signals or wake pipes.

#include "Tcp.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <thread>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

#include <climits>
#include <system_error>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace affresco::net::tcp {

namespace {

/// The longest one poll of a listener, or of a connection being opened, waits before looking at close() again.
constexpr std::chrono::milliseconds pollSlice{100};
/// The most bytes one receive() reads.
constexpr std::size_t receiveBufferBytes = 65536;

/* The platform */

#ifdef _WIN32

using Native = SOCKET;                      ///< A socket as the system has it.
constexpr Native noSocket = INVALID_SOCKET; ///< What socket() and accept() return on failure.
using AddressLength = int;                  ///< The type of an address's length.

/// Starts Winsock once for the process (never cleaned up: sockets may live until it exits).
/// @return Whether it started.
bool startSockets() {
	static const bool started = [] {
		WSADATA data{};
		return WSAStartup(MAKEWORD(2, 2), &data) == 0;
	}();
	return started;
}

/// Describes the last error of this thread.
/// @return The description.
std::string lastError() { return std::system_category().message(WSAGetLastError()); }

/// Closes a socket.
/// @param socket The socket.
void closeNative(Native socket) noexcept { closesocket(socket); }

/// Keeps a socket from the programs the host starts: a browser opened for a sign-in, a shell or a debug
/// adapter must not hold a connection or the listener.
/// @param socket The socket, or noSocket.
/// @return It.
Native hostOnly(Native socket) noexcept {
	if(socket != noSocket) SetHandleInformation(reinterpret_cast<HANDLE>(socket), HANDLE_FLAG_INHERIT, 0);
	return socket;
}

/// Waits for a socket.
/// @param socket The socket.
/// @param events POLLIN or POLLOUT.
/// @param milliseconds The longest wait.
/// @return Above 0 when ready, 0 on a timeout, below 0 on an error.
int pollNative(Native socket, short events, int milliseconds) {
	WSAPOLLFD watched{socket, events, 0};
	return WSAPoll(&watched, 1, milliseconds);
}

using Watched = WSAPOLLFD; ///< A socket several of which are waited on at once.

/// Waits for any of several sockets to be readable, for as long as it takes.
/// @param watched The sockets.
/// @return Above 0 when one is, 0 to look again, below 0 on an error.
int pollAll(std::vector<Watched>& watched) { return WSAPoll(watched.data(), static_cast<ULONG>(watched.size()), -1); }

/// Whether a close() of ours wakes a poll on the same connection: not promised by Winsock.
constexpr bool closeWakesPoll = false;

/// Makes a socket's calls wait for it, or return at once.
/// @param socket The socket.
/// @param blocking Whether they wait.
void setBlocking(Native socket, bool blocking) noexcept {
	u_long nonBlocking = blocking ? 0 : 1;
	ioctlsocket(socket, FIONBIO, &nonBlocking);
}

/// Whether the last connect() is still under way.
bool connecting() noexcept { return WSAGetLastError() == WSAEWOULDBLOCK; }

/// Receives into a buffer.
/// @param socket The socket.
/// @param data The buffer.
/// @param size Its size.
/// @return How many bytes, 0 when the peer closed, below 0 on an error.
std::ptrdiff_t receiveNative(Native socket, char* data, std::size_t size) {
	return recv(socket, data, static_cast<int>(size), 0);
}

/// Sends what fits now, never waiting for room (a peer that stops reading would hold it forever). Winsock has
/// no MSG_DONTWAIT, so the socket is made non-blocking; only sends see it, as receives wait for data in poll first.
/// @param socket The socket.
/// @param data The bytes.
/// @param size How many (at most INT_MAX are sent by one call).
/// @return How many were sent, 0 if none fit now, below 0 on an error.
std::ptrdiff_t sendNative(Native socket, const char* data, std::size_t size) {
	u_long nonBlocking = 1;
	if(ioctlsocket(socket, FIONBIO, &nonBlocking) != 0) return -1;
	const int sent = send(socket, data, static_cast<int>(std::min<std::size_t>(size, INT_MAX)), 0);
	if(sent == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) return 0;
	return sent;
}

/// Nothing to do: Winsock reports a peer that went away as an error from send(), with no signal.
void ignoreBrokenPipes(Native) noexcept {}

/// Ends both directions of a socket without closing it, so a call blocked on it returns.
/// @param socket The socket.
void shutDownNative(Native socket) noexcept { shutdown(socket, SD_BOTH); }

#else

using Native = int;              ///< A socket as the system has it.
constexpr Native noSocket = -1;  ///< What socket() and accept() return on failure.
using AddressLength = socklen_t; ///< The type of an address's length.

/// Nothing to start on POSIX.
bool startSockets() { return true; }

/// Describes the last error of this thread.
std::string lastError() { return std::strerror(errno); }

/// Closes a socket.
/// @param socket The socket.
void closeNative(Native socket) noexcept { ::close(socket); }

/// Keeps a socket from the programs the host starts (close-on-exec): a browser opened for a sign-in, a shell
/// or a debug adapter must not hold a connection or the listener.
/// @param socket The socket, or noSocket.
/// @return It.
Native hostOnly(Native socket) noexcept {
	if(socket != noSocket) fcntl(socket, F_SETFD, FD_CLOEXEC);
	return socket;
}

/// Waits for a socket.
/// @param socket The socket.
/// @param events POLLIN or POLLOUT.
/// @param milliseconds The longest wait.
/// @return Above 0 when ready, 0 on a timeout (or a signal), below 0 on an error.
int pollNative(Native socket, short events, int milliseconds) {
	pollfd watched{socket, events, 0};
	const int result = poll(&watched, 1, milliseconds);
	return result < 0 && errno == EINTR ? 0 : result;
}

using Watched = pollfd; ///< A socket several of which are waited on at once.

/// Waits for any of several sockets to be readable, for as long as it takes.
/// @param watched The sockets.
/// @return Above 0 when one is, 0 to look again (a signal), below 0 on an error.
int pollAll(std::vector<Watched>& watched) {
	const int result = poll(watched.data(), static_cast<nfds_t>(watched.size()), -1);
	return result < 0 && errno == EINTR ? 0 : result;
}

/// Whether a close() of ours wakes a poll on the same connection: shutdown() does.
constexpr bool closeWakesPoll = true;

/// Makes a socket's calls wait for it, or return at once.
/// @param socket The socket.
/// @param blocking Whether they wait.
void setBlocking(Native socket, bool blocking) noexcept {
	const int flags = fcntl(socket, F_GETFL, 0);
	if(flags >= 0) fcntl(socket, F_SETFL, blocking ? flags & ~O_NONBLOCK : flags | O_NONBLOCK);
}

/// Whether the last connect() is still under way.
bool connecting() noexcept { return errno == EINPROGRESS; }

/// Receives into a buffer.
/// @param socket The socket.
/// @param data The buffer.
/// @param size Its size.
/// @return How many bytes, 0 when the peer closed, below 0 on an error.
std::ptrdiff_t receiveNative(Native socket, char* data, std::size_t size) { return recv(socket, data, size, 0); }

/// Sends what fits now, never waiting for room (a peer that stops reading would hold it forever).
/// @param socket The socket.
/// @param data The bytes.
/// @param size How many.
/// @return How many were sent, 0 if none fit now, below 0 on an error.
std::ptrdiff_t sendNative(Native socket, const char* data, std::size_t size) {
#ifdef MSG_NOSIGNAL
	const ssize_t sent = ::send(socket, data, size, MSG_NOSIGNAL | MSG_DONTWAIT);
#else
	const ssize_t sent = ::send(socket, data, size, MSG_DONTWAIT);
#endif
	if(sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return 0;
	return sent;
}

/// Ends both directions of a socket without closing it, so a call blocked on it returns.
/// @param socket The socket.
void shutDownNative(Native socket) noexcept { ::shutdown(socket, SHUT_RDWR); }

/// Keeps writes to a peer that went away from killing the app (SIGPIPE).
/// @param socket The socket.
void ignoreBrokenPipes([[maybe_unused]] Native socket) noexcept {
#ifdef SO_NOSIGPIPE
	const int on = 1;
	setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
}

#endif

/* Shared by both */

/// The handle of a native socket.
/// @param socket The socket.
Handle handleOf(Native socket) noexcept { return static_cast<Handle>(socket); }

/// The native socket of a handle.
/// @param handle The handle.
Native nativeOf(Handle handle) noexcept { return static_cast<Native>(handle); }

/// The address of a connected peer, without its port.
/// @param address The address accept() gave.
std::string addressText(const sockaddr_storage& address) {
	std::array<char, INET6_ADDRSTRLEN> text{};
	const void* bytes = address.ss_family == AF_INET6
	                        ? static_cast<const void*>(&reinterpret_cast<const sockaddr_in6&>(address).sin6_addr)
	                        : static_cast<const void*>(&reinterpret_cast<const sockaddr_in&>(address).sin_addr);
	if(!inet_ntop(address.ss_family, bytes, text.data(), text.size())) return "unknown";
	return text.data();
}

/// Parses an address into a socket address.
/// @param host "127.0.0.1", "::1", "0.0.0.0", "::".
/// @param port The port.
/// @param address Receives it.
/// @return Its length, or 0 if the host isn't an address.
AddressLength parseAddress(const std::string& host, std::uint16_t port, sockaddr_storage& address) {
	address = {};
	auto& v4 = reinterpret_cast<sockaddr_in&>(address);
	if(inet_pton(AF_INET, host.c_str(), &v4.sin_addr) == 1) {
		v4.sin_family = AF_INET;
		v4.sin_port = htons(port);
		return static_cast<AddressLength>(sizeof(sockaddr_in));
	}
	auto& v6 = reinterpret_cast<sockaddr_in6&>(address);
	if(inet_pton(AF_INET6, host.c_str(), &v6.sin6_addr) == 1) {
		v6.sin6_family = AF_INET6;
		v6.sin6_port = htons(port);
		return static_cast<AddressLength>(sizeof(sockaddr_in6));
	}
	return 0;
}

/// The port a bound socket has.
/// @param socket The socket.
std::uint16_t boundPort(Native socket) {
	sockaddr_storage address{};
	auto length = static_cast<AddressLength>(sizeof(address));
	if(getsockname(socket, reinterpret_cast<sockaddr*>(&address), &length) != 0) return 0;
	return ntohs(address.ss_family == AF_INET6 ? reinterpret_cast<const sockaddr_in6&>(address).sin6_port
	                                           : reinterpret_cast<const sockaddr_in&>(address).sin_port);
}

/// Makes a socket for a connection: no delay (small frames go at once), no SIGPIPE.
/// @param socket The socket.
void prepare(Native socket) noexcept {
	const int on = 1;
	setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&on), sizeof(on));
	ignoreBrokenPipes(socket);
}

/// Waits for a connect() under way.
/// @param socket The socket, not blocking.
/// @param timeout The longest wait.
/// @param cancelled Ends the wait once it is true.
/// @return Whether it connected.
bool awaitConnect(Native socket, std::chrono::milliseconds timeout, const std::atomic<bool>& cancelled) {
	const auto deadline = std::chrono::steady_clock::now() + timeout;
	int ready = 0;
	while(ready == 0) {
		if(cancelled || std::chrono::steady_clock::now() >= deadline) return false;
		ready = pollNative(socket, POLLOUT, static_cast<int>(pollSlice.count()));
	}
	int failure = 0;
	auto length = static_cast<AddressLength>(sizeof(failure));
	return ready > 0 && getsockopt(socket, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&failure), &length) == 0 &&
	       failure == 0;
}

/// Makes a socket that wakes a poll: UDP on the loopback, connected to its own address, so that a byte sent on it
/// is a byte to read. The same on every platform, where a pipe can't be polled on Windows.
/// @return It, or noSocket.
Native makeWaker() {
	const Native socket = hostOnly(::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
	if(socket == noSocket) return noSocket;
	sockaddr_storage address{};
	AddressLength length = parseAddress("127.0.0.1", 0, address);
	auto* const generic = reinterpret_cast<sockaddr*>(&address);
	if(bind(socket, generic, length) != 0 || getsockname(socket, generic, &length) != 0 ||
	   ::connect(socket, generic, length) != 0) {
		closeNative(socket);
		return noSocket;
	}
	setBlocking(socket, false);
	return socket;
}

} // namespace

Connection::~Connection() { closeNative(nativeOf(handle_)); }

std::unique_ptr<Connection> Connection::open(const std::string& host, std::uint16_t port) {
	if(!startSockets()) return nullptr;
	addrinfo hints{};
	hints.ai_socktype = SOCK_STREAM;
	addrinfo* found = nullptr;
	if(getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &found) != 0) return nullptr;
	std::unique_ptr<Connection> connection;
	for(const addrinfo* at = found; at && !connection; at = at->ai_next) {
		const Native socket = hostOnly(::socket(at->ai_family, at->ai_socktype, at->ai_protocol));
		if(socket == noSocket) continue;
		if(::connect(socket, at->ai_addr, static_cast<AddressLength>(at->ai_addrlen)) != 0) {
			closeNative(socket);
			continue;
		}
		prepare(socket);
		connection = std::make_unique<Connection>(handleOf(socket), host);
	}
	freeaddrinfo(found);
	return connection;
}

std::unique_ptr<Connection> Connection::open(const std::string& address, std::uint16_t port,
                                             std::chrono::milliseconds timeout, const std::atomic<bool>& cancelled) {
	sockaddr_storage target{};
	const AddressLength length = parseAddress(address, port, target);
	if(length == 0 || !startSockets()) return nullptr;
	const Native socket = hostOnly(::socket(target.ss_family, SOCK_STREAM, IPPROTO_TCP));
	if(socket == noSocket) return nullptr;
	setBlocking(socket, false);
	const bool connected = ::connect(socket, reinterpret_cast<const sockaddr*>(&target), length) == 0 ||
	                       (connecting() && awaitConnect(socket, timeout, cancelled));
	if(!connected) {
		closeNative(socket);
		return nullptr;
	}
	setBlocking(socket, true);
	prepare(socket);
	return std::make_unique<Connection>(handleOf(socket), address);
}

void Connection::waitQuietly() noexcept {
	if constexpr(closeWakesPoll) slice_ = std::chrono::minutes{1};
}

int Connection::wait(bool write, std::chrono::milliseconds timeout) {
	const auto deadline = std::chrono::steady_clock::now() + timeout;
	while(!closed_) {
		const auto left =
		    std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
		if(left.count() < 0) return 0;
		const int result =
		    pollNative(nativeOf(handle_), write ? POLLOUT : POLLIN, static_cast<int>(std::min(left, slice_).count()));
		if(result != 0) return result > 0 ? 1 : -1;
	}
	return -1;
}

Received Connection::receive(std::string& into, std::chrono::milliseconds timeout) {
	const int ready = wait(false, timeout);
	if(ready == 0) return Received::TimedOut;
	if(ready < 0) return Received::Failed;
	if(!received_) received_ = std::make_unique_for_overwrite<char[]>(receiveBufferBytes); // NOLINT(*-avoid-c-arrays)
	const auto count = receiveNative(nativeOf(handle_), received_.get(), receiveBufferBytes);
	if(count == 0) return Received::Closed;
	if(count < 0) return Received::Failed;
	into.append(received_.get(), static_cast<std::size_t>(count));
	return Received::Data;
}

bool Connection::send(std::string_view bytes, std::chrono::milliseconds timeout) {
	const auto deadline = std::chrono::steady_clock::now() + timeout;
	while(!bytes.empty()) {
		const auto left =
		    std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
		if(wait(true, std::max(left, std::chrono::milliseconds{0})) != 1) return false;
		const auto count = sendNative(nativeOf(handle_), bytes.data(), bytes.size());
		if(count < 0) return false; // 0: no room after all, so wait again
		bytes.remove_prefix(static_cast<std::size_t>(count));
	}
	return true;
}

void Connection::close() noexcept {
	closed_ = true;
	// The socket stays open until the destructor, but a send the system blocks in anyway (MSG_DONTWAIT isn't always
	// honoured) returns now: the thread that destroys this joins the writer, and would wait for it forever
	shutDownNative(nativeOf(handle_));
}

std::unique_ptr<Listener> Listener::open(const std::string& host, std::uint16_t port, std::string& error) {
	sockaddr_storage address{};
	const AddressLength length = parseAddress(host, port, address);
	if(length == 0) {
		error = "'" + host + "' isn't an IP address";
		return nullptr;
	}
	if(!startSockets()) {
		error = "the sockets could not start";
		return nullptr;
	}
	const Native socket = hostOnly(::socket(address.ss_family, SOCK_STREAM, IPPROTO_TCP));
	const int on = 1;
#ifndef _WIN32
	if(socket != noSocket) setsockopt(socket, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on)); // restart while TIME_WAIT
#else
	if(socket != noSocket)
		setsockopt(socket, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&on), sizeof(on));
#endif
	if(socket == noSocket || bind(socket, reinterpret_cast<const sockaddr*>(&address), length) != 0 ||
	   listen(socket, 64) != 0) {
		error = lastError();
		if(socket != noSocket) closeNative(socket);
		return nullptr;
	}
	return std::make_unique<Listener>(handleOf(socket), boundPort(socket));
}

Listener::~Listener() { closeNative(nativeOf(handle_)); }

std::unique_ptr<Connection> Listener::accept() {
	while(!closed_) {
		const int ready = pollNative(nativeOf(handle_), POLLIN, static_cast<int>(pollSlice.count()));
		if(ready < 0) return nullptr;
		if(ready == 0) continue;
		sockaddr_storage address{};
		auto length = static_cast<AddressLength>(sizeof(address));
		const Native socket = hostOnly(::accept(nativeOf(handle_), reinterpret_cast<sockaddr*>(&address), &length));
		if(socket == noSocket) continue; // the peer went away before it was accepted
		prepare(socket);
		return std::make_unique<Connection>(handleOf(socket), addressText(address));
	}
	return nullptr;
}

std::unique_ptr<Listeners> Listeners::open(std::string& error) {
	const Native waker = startSockets() ? makeWaker() : noSocket;
	if(waker != noSocket) return std::make_unique<Listeners>(handleOf(waker));
	error = lastError();
	return nullptr;
}

Listeners::~Listeners() { closeNative(nativeOf(waker_)); }

std::vector<std::string> Listeners::listenOn(const std::vector<std::string>& addresses, std::uint16_t port,
                                             std::string& error) {
	std::vector<std::string> open;
	{
		const std::scoped_lock lock(mutex_);
		std::vector<Entry> kept;
		for(const std::string& address : addresses) {
			std::shared_ptr<Listener> socket;
			for(const Entry& entry : entries_)
				if(entry.address == address) socket = entry.socket;
			if(!socket) socket = Listener::open(address, port_ != 0 ? port_.load() : port, error);
			if(!socket) continue;
			setBlocking(nativeOf(socket->handle()), false); // a peer gone before accept() mustn't hold it
			port_ = socket->port();
			open.push_back(address);
			kept.push_back({address, std::move(socket)});
		}
		entries_ = std::move(kept);
	}
	wake();
	return open;
}

std::unique_ptr<Connection> Listeners::accept() {
	if(closed_) return nullptr;
	std::vector<Entry> entries; // held while waited on, so listenOn() closes none under the poll
	{
		const std::scoped_lock lock(mutex_);
		entries = entries_;
	}
	std::vector<Watched> watched{{nativeOf(waker_), POLLIN, 0}};
	for(const Entry& entry : entries) watched.push_back({nativeOf(entry.socket->handle()), POLLIN, 0});
	if(pollAll(watched) <= 0) {
		std::this_thread::sleep_for(pollSlice); // an error that lasts mustn't spin
		return nullptr;
	}
	if(watched.front().revents != 0) {
		std::array<char, 16> bytes{};
		while(receiveNative(nativeOf(waker_), bytes.data(), bytes.size()) > 0) {
		} // every wake() so far
		return nullptr;
	}
	for(std::size_t i = 0; i < entries.size(); ++i)
		if(watched[i + 1].revents != 0) return take(*entries[i].socket);
	return nullptr;
}

std::unique_ptr<Connection> Listeners::take(const Listener& socket) {
	sockaddr_storage address{};
	auto length = static_cast<AddressLength>(sizeof(address));
	const Native accepted =
	    hostOnly(::accept(nativeOf(socket.handle()), reinterpret_cast<sockaddr*>(&address), &length));
	if(accepted == noSocket) {
		std::this_thread::sleep_for(std::chrono::milliseconds{10}); // out of descriptors mustn't spin
		return nullptr;
	}
	setBlocking(accepted, true); // it may have the listener's mode
	prepare(accepted);
	return std::make_unique<Connection>(handleOf(accepted), addressText(address));
}

void Listeners::wake() const noexcept {
	const char byte = 1;
	static_cast<void>(::send(nativeOf(waker_), &byte, 1, 0));
}

void Listeners::close() noexcept {
	closed_ = true;
	wake();
}

std::optional<std::pair<std::string, std::uint16_t>> splitAddress(std::string_view address) {
	const auto colon = address.rfind(':');
	if(colon == std::string_view::npos || colon == 0) return std::nullopt;
	std::string_view host = address.substr(0, colon);
	if(host.starts_with('[') && host.ends_with(']')) host = host.substr(1, host.size() - 2);
	const auto digits = address.substr(colon + 1);
	if(digits.empty() || digits.size() > 5) return std::nullopt;
	unsigned port = 0;
	for(const char c : digits) {
		if(c < '0' || c > '9') return std::nullopt;
		port = port * 10 + static_cast<unsigned>(c - '0');
	}
	if(port > 65535) return std::nullopt;
	return std::pair{std::string(host), static_cast<std::uint16_t>(port)};
}

} // namespace affresco::net::tcp
