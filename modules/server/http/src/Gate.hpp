#pragma once

/// @file
/// Who may ask what: the names a server answers to, whom a request comes from, and what a page of another website may
/// do. No sockets and no threads: a request and the options in, a decision out.

#include "affresco/http/Server.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::http {

/// A network of addresses: "10.0.0.0/8", "::1".
class Network {
public:
	/// Reads one.
	/// @param text The address, with how many of its bits count after a "/" (all, without one).
	/// @return It; nothing if it isn't one.
	[[nodiscard]] static std::optional<Network> read(std::string_view text);
	/// Whether an address is in it.
	/// @param address The address; an IPv4 one written as IPv6 is the IPv4 one.
	/// @return true if so.
	[[nodiscard]] bool has(const std::string& address) const;

private:
	std::array<std::uint8_t, 16> bytes_{}; ///< Its address; an IPv4 one is written as IPv6 ("::ffff:10.0.0.0").
	unsigned bits_ = 128;                  ///< How many of its first bits count.
};

/// Decides on requests, before a handler sees one.
class Gate {
public:
	/// Takes the server's names and rules.
	/// @param options The server's.
	/// @param port The port it listens on.
	/// @throws std::runtime_error If an address, an origin or a network isn't one.
	Gate(const ServerOptions& options, std::uint16_t port);

	/// Where a request's page is.
	enum class Origin : std::uint8_t {
		None,   ///< It says none: not a browser's, or a page's own that only reads.
		Own,    ///< This server.
		Listed, ///< Another website the server names.
		Other   ///< Any other.
	};

	/// Whether the server answers to a name.
	/// @param host The Host header, in lower case.
	/// @return true if so.
	[[nodiscard]] bool isHost(std::string_view host) const;
	/// Whom a request comes from.
	/// @param address The socket's address.
	/// @param request The request.
	/// @return They.
	[[nodiscard]] Client clientOf(const std::string& address, const Request& request) const;
	/// Whether an address is the entry's.
	/// @param address The socket's address.
	/// @return true if so.
	[[nodiscard]] bool isEntry(const std::string& address) const;
	/// Where a request's page is.
	/// @param request The request.
	/// @return See Origin.
	[[nodiscard]] Origin originOf(const Request& request) const;
	/// Whether a request that matched a route may go on.
	/// @param request The request.
	/// @param route The route.
	/// @return Whether.
	[[nodiscard]] bool admits(const Request& request, const Route& route) const;
	/// The engine's headers for pages of other websites.
	/// @param request The request.
	/// @return They: none when the server names no other website.
	[[nodiscard]] std::vector<Header> crossHeaders(const Request& request) const;
	/// Answers an OPTIONS request.
	/// @param request The request.
	/// @param routes The server's.
	/// @param cross Receives what a page of another website may ask, beside crossHeaders().
	/// @return The answer.
	[[nodiscard]] Answer options(const Request& request, const Router& routes, std::vector<Header>& cross) const;
	/// What a route's handler sees of a request.
	/// @param request The request; loses its body.
	/// @param match The route it matched; loses its parameters.
	/// @param client Whom it comes from.
	/// @return It.
	[[nodiscard]] Call callOf(Request& request, Router::Match& match, Client client) const;
	/// Why a route's answer can't be sent: answerFault(), or it sets the session's cookie and isn't the engine's.
	/// @param cookies The answer's.
	/// @param route The route.
	/// @return The reason; nothing if it can be sent.
	[[nodiscard]] std::optional<std::string> cookieFault(const std::vector<Cookie>& cookies, const Route& route) const;
	/// The address to open the server at.
	/// @return It.
	[[nodiscard]] const std::string& url() const noexcept { return url_; }

private:
	std::string url_;                  ///< See url().
	bool secure_ = false;              ///< Whether people reach it over TLS.
	std::vector<std::string> hosts_;   ///< The names it answers to.
	std::vector<std::string> own_;     ///< Its own origins.
	std::vector<std::string> origins_; ///< ServerOptions::origins.
	std::vector<Network> entry_;       ///< Entry::from.
	std::size_t hops_ = 1;             ///< Entry::hops.
	std::string session_;              ///< ServerOptions::sessionCookie.
};

} // namespace affresco::http
