/// @file
/// Sockets that never wait, on POSIX and on Winsock.

#include "Sockets.hpp"

#include <algorithm>
#include <array>
#include <climits>
#include <cstring>
#include <stdexcept>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace affresco::http {

namespace {

/// Connections that may wait to be accepted.
constexpr int backlog = 1024;

/* The platform */

#ifdef _WIN32

using Native = SOCKET;                      ///< A socket as the system has it.
constexpr Native noSocket = INVALID_SOCKET; ///< What the system returns on failure.
using AddressLength = int;                  ///< The type of an address's length.

/// Starts Winsock once for the process.
/// @return Whether it started.
bool startSockets() {
	static const bool started = [] {
		WSADATA data{};
		return WSAStartup(MAKEWORD(2, 2), &data) == 0;
	}();
	return started;
}
/// The last error's code.
/// @return It.
int lastError() noexcept { return WSAGetLastError(); }
/// Whether an error only says that nothing can be done now.
/// @param error Its code.
/// @return true if so.
bool isLater(int error) noexcept { return error == WSAEWOULDBLOCK || error == WSAEINTR; }
/// Whether accept() failed because the peer had gone.
/// @param error The error's code.
/// @return true if so.
bool isPeers(int error) noexcept { return error == WSAECONNRESET; }
/// Closes a socket.
/// @param socket It.
void closeNative(Native socket) noexcept { closesocket(socket); }
/// Makes a socket's calls return at once, and keeps it from the programs this one starts.
/// @param socket It.
void prepare(Native socket) noexcept {
	u_long on = 1;
	ioctlsocket(socket, FIONBIO, &on);
	SetHandleInformation(reinterpret_cast<HANDLE>(socket), HANDLE_FLAG_INHERIT, 0);
}
constexpr int sendFlags = 0;                       ///< No signal here when the peer has gone.
constexpr int noMoreToSend = SD_SEND;              ///< shutdown()'s, for the end of what is sent.
constexpr int addressOption = SO_EXCLUSIVEADDRUSE; ///< Nobody else may take the port.

#else

using Native = int;              ///< A socket as the system has it.
constexpr Native noSocket = -1;  ///< What the system returns on failure.
using AddressLength = socklen_t; ///< The type of an address's length.

/// Nothing to start on POSIX.
/// @return true.
bool startSockets() { return true; }
/// The last error's code.
/// @return It.
int lastError() noexcept { return errno; }
/// Whether an error only says that nothing can be done now.
/// @param error Its code.
/// @return true if so.
bool isLater(int error) noexcept {
	return error == EAGAIN || error == EINTR || error == EWOULDBLOCK; // NOLINT(misc-redundant-expression)
}
/// Whether accept() failed because the peer had gone.
/// @param error The error's code.
/// @return true if so.
bool isPeers(int error) noexcept { return error == ECONNABORTED || error == EPROTO; }
/// Closes a socket.
/// @param socket It.
void closeNative(Native socket) noexcept { ::close(socket); }
/// Makes a socket's calls return at once, keeps it from the programs this one starts, and keeps a write to a peer
/// that went away from ending this program.
/// @param socket It.
void prepare(Native socket) noexcept {
	const int flags = fcntl(socket, F_GETFL, 0);
	if(flags >= 0) fcntl(socket, F_SETFL, flags | O_NONBLOCK);
	fcntl(socket, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
	const int on = 1;
	setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
}
#ifdef MSG_NOSIGNAL
constexpr int sendFlags = MSG_NOSIGNAL; ///< No signal when the peer has gone.
#else
constexpr int sendFlags = 0; ///< prepare() sees to it.
#endif
constexpr int noMoreToSend = SHUT_WR;       ///< shutdown()'s, for the end of what is sent.
constexpr int addressOption = SO_REUSEADDR; ///< A server starts again while old connections of its port end.

#endif

/* Shared by both */

/// The native socket of a handle.
/// @param handle The handle.
/// @return It.
Native nativeOf(Handle handle) noexcept { return static_cast<Native>(handle); }

/// Sets an option of a socket that is a number.
/// @param socket The socket. @param level The option's level. @param option The option. @param value Its value.
void set(Native socket, int level, int option, int value) noexcept {
	setsockopt(socket, level, option, reinterpret_cast<const char*>(&value), sizeof(value));
}

/// Reads an address.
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
	if(inet_pton(AF_INET6, host.c_str(), &v6.sin6_addr) != 1) return 0;
	v6.sin6_family = AF_INET6;
	v6.sin6_port = htons(port);
	return static_cast<AddressLength>(sizeof(sockaddr_in6));
}

/// An address as text, without its port.
/// @param address The address.
/// @return It.
std::string addressText(const sockaddr_storage& address) {
	std::array<char, INET6_ADDRSTRLEN> text{};
	const void* const bytes = address.ss_family == AF_INET6
	                              ? static_cast<const void*>(&reinterpret_cast<const sockaddr_in6&>(address).sin6_addr)
	                              : static_cast<const void*>(&reinterpret_cast<const sockaddr_in&>(address).sin_addr);
	return inet_ntop(address.ss_family, bytes, text.data(), text.size()) ? text.data() : "unknown";
}

} // namespace

NativeSocket& NativeSocket::operator=(NativeSocket&& other) noexcept {
	if(this != &other) {
		reset();
		handle_ = other.handle_;
		other.handle_ = noHandle;
	}
	return *this;
}

void NativeSocket::reset() noexcept {
	if(handle_ != noHandle) closeNative(nativeOf(handle_));
	handle_ = noHandle;
}

NativeSocket NativeSocket::listenOn(const std::string& host, std::uint16_t port, std::string& error) {
	sockaddr_storage address{};
	const AddressLength length = parseAddress(host, port, address);
	if(length == 0 || !startSockets()) {
		error = length == 0 ? "'" + host + "' isn't an IP address" : "the sockets could not start";
		return NativeSocket();
	}
	const Native native = ::socket(address.ss_family, SOCK_STREAM, IPPROTO_TCP);
	NativeSocket socket(native == noSocket ? noHandle : static_cast<Handle>(native));
	if(socket) {
		prepare(native);
		set(native, SOL_SOCKET, addressOption, 1);
	}
	if(!socket || bind(native, reinterpret_cast<const sockaddr*>(&address), length) != 0 ||
	   listen(native, backlog) != 0) {
		error = std::system_category().message(lastError());
		return NativeSocket();
	}
	return socket;
}

std::uint16_t NativeSocket::port() const {
	sockaddr_storage address{};
	auto length = static_cast<AddressLength>(sizeof(address));
	if(getsockname(nativeOf(handle_), reinterpret_cast<sockaddr*>(&address), &length) != 0) return 0;
	return ntohs(address.ss_family == AF_INET6 ? reinterpret_cast<const sockaddr_in6&>(address).sin6_port
	                                           : reinterpret_cast<const sockaddr_in&>(address).sin_port);
}

NativeSocket NativeSocket::accept(std::string& address, bool& failed) const {
	sockaddr_storage from{};
	auto length = static_cast<AddressLength>(sizeof(from));
	const Native native = ::accept(nativeOf(handle_), reinterpret_cast<sockaddr*>(&from), &length);
	if(native == noSocket) {
		const int error = lastError();
		failed = !isLater(error) && !isPeers(error);
		return NativeSocket();
	}
	prepare(native);
	set(native, IPPROTO_TCP, TCP_NODELAY, 1); // small answers and messages go at once
	address = addressText(from);
	return NativeSocket(static_cast<Handle>(native));
}

std::ptrdiff_t NativeSocket::read(char* into, std::size_t size) const {
#ifdef _WIN32
	const std::ptrdiff_t count =
	    recv(nativeOf(handle_), into, static_cast<int>(std::min<std::size_t>(size, INT_MAX)), 0);
#else
	const std::ptrdiff_t count = recv(nativeOf(handle_), into, size, 0);
#endif
	if(count > 0) return count;
	return count < 0 && isLater(lastError()) ? 0 : -1;
}

std::ptrdiff_t NativeSocket::write(std::string_view bytes) const {
#ifdef _WIN32
	const std::ptrdiff_t count = send(nativeOf(handle_), bytes.data(),
	                                  static_cast<int>(std::min<std::size_t>(bytes.size(), INT_MAX)), sendFlags);
#else
	const std::ptrdiff_t count = send(nativeOf(handle_), bytes.data(), bytes.size(), sendFlags);
#endif
	if(count >= 0) return count;
	return isLater(lastError()) ? 0 : -1;
}

void NativeSocket::finishWriting() const noexcept { shutdown(nativeOf(handle_), noMoreToSend); }

Waker::Waker() {
	const Native native = startSockets() ? ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP) : noSocket;
	if(native != noSocket) {
		socket_ = NativeSocket(static_cast<Handle>(native));
		sockaddr_storage address{};
		AddressLength length = parseAddress("127.0.0.1", 0, address);
		auto* const generic = reinterpret_cast<sockaddr*>(&address);
		if(bind(native, generic, length) == 0 && getsockname(native, generic, &length) == 0 &&
		   ::connect(native, generic, length) == 0) {
			prepare(native);
			return;
		}
	}
	throw std::runtime_error("A socket couldn't be made: " + std::system_category().message(lastError()));
}

void Waker::wake() const noexcept {
	const char byte = 1;
	static_cast<void>(::send(nativeOf(socket_.handle()), &byte, 1, sendFlags));
}

void Waker::clear() const noexcept {
	std::array<char, 64> bytes{};
	while(socket_.read(bytes.data(), bytes.size()) > 0) {
	}
}

} // namespace affresco::http
