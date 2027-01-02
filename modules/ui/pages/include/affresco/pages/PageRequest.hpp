#pragma once

/// @file
/// What an app's pages are asked for, and what they answer: in words of their own, so that whatever listens can join
/// them to its requests (apps/server does). Every byte comes from whoever can reach the server.

#include <array>
#include <chrono>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::pages {

/// Whom a request comes from.
struct PageClient {
	std::string address{}; ///< As it is counted: an IPv6 address is its /64 network.
	bool secure = false;   ///< Whether people reach the server over TLS.
};

/// The headers of a request that pages read (PageRequest::read()), in lower case.
inline constexpr std::array<std::string_view, 5> pageHeaders{"accept-encoding", "accept-language", "sec-ch-ua-mobile",
                                                             "sec-fetch-site", "user-agent"};

/// A request of a browser's, which whatever listens has found to be for this server; one that changes something comes
/// from a page of its own.
struct PageRequest {
	std::string method{};                 ///< "GET", "HEAD" or "POST".
	std::string path{};                   ///< The target without its query, as sent: nothing is decoded.
	std::string cookie{};                 ///< The value of the cookie cookieName() names; empty without one.
	std::optional<std::string> token{};   ///< The field "token" of the form it posts; nothing if there is none.
	std::string languages{};              ///< Accept-Language.
	std::string agent{};                  ///< User-Agent; never logged.
	std::string site{};                   ///< Sec-Fetch-Site, in lower case.
	std::optional<bool> mobile{};         ///< Sec-CH-UA-Mobile; nothing if the browser didn't say.
	std::vector<std::string> encodings{}; ///< Accept-Encoding: those it takes, in lower case, without their weights.
	PageClient client{};                  ///< Whom it comes from.

	/// Reads a header.
	/// @param name Its name, in lower case: one of pageHeaders, or it changes nothing.
	/// @param value Its value.
	void read(std::string_view name, std::string_view value);
};

/// The name of the pages' cookie. A cookie of one port is sent to every port of the same host, so the port is in it.
/// @param host The name the server was asked by, with its port.
/// @param secure Whether people reach it over TLS.
/// @return It.
[[nodiscard]] std::string cookieName(std::string_view host, bool secure);

/// The answer to a request. Scripts mustn't read its cookie, and no other site's request may carry it.
struct PageAnswer {
	int status = 200;                                           ///< The HTTP status.
	std::string type{};                                         ///< Content-Type; empty for none.
	std::shared_ptr<const std::string> body{};                  ///< The body; null for none.
	std::string encoding{};                                     ///< Content-Encoding of the body; empty for none.
	std::string cache = "no-store";                             ///< Cache-Control.
	std::string tag{};                                          ///< ETag, with its quotes; empty for none.
	std::string policy{};                                       ///< Content-Security-Policy; empty: allow nothing.
	std::vector<std::pair<std::string, std::string>> headers{}; ///< Others: names and values this module wrote.
	std::optional<std::string> cookie{};                        ///< What cookieName() is set to; empty takes it away.
};

/// An answer that says only its status.
/// @param status The HTTP status.
/// @return The answer.
[[nodiscard]] PageAnswer statusAnswer(int status);

/// Whether a page's script may join its session, over a WebSocket.
struct PageAdmission {
	int status = 0;                      ///< 0 if it may, else the HTTP status of the refusal.
	std::optional<std::string> cookie{}; ///< What cookieName() is set to with the answer.
	std::string visitor{};               ///< For AppPages::opened(): what their cookie says.
	std::string person{};                ///< The same: their name, if they signed in.
	std::size_t messageBytes = 0;        ///< The longest message on it; 0 for the listener's own limit.
};

/// The language to answer in: the first the browser prefers that there is, by its whole tag, then by its language
/// alone.
/// @param accepted The Accept-Language header.
/// @param offered The languages there are ("en", "fr", "pt-BR"); the first is the default.
/// @return One of @p offered; empty if there is none.
[[nodiscard]] std::string languageFor(std::string_view accepted, const std::vector<std::string>& offered);

} // namespace affresco::pages
