#pragma once

/// @file
/// A request, twice: as it came (Request), which only the engine reads, and as a route's handler sees it (Call), with
/// nothing in it that the route didn't declare.

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::http {

/// One header of a request or an answer.
struct Header {
	std::string name{};  ///< Its name; a request's are in lower case.
	std::string value{}; ///< Its value, without the spaces around it.
};

/// A request as it was read (RequestReader.hpp). Every byte of it comes from whoever can reach the server.
struct Request {
	std::string method{};          ///< "GET", "HEAD", "POST", "PUT", "PATCH", "DELETE" or "OPTIONS".
	std::string path{};            ///< The target without its query, as sent: nothing is decoded.
	std::string query{};           ///< What follows its first "?", as sent.
	std::string host{};            ///< Host, in lower case.
	std::vector<Header> headers{}; ///< All of them, in order.
	std::string body{};            ///< The body, without its framing.
	bool keepAlive = true;         ///< Whether the connection may take another request.
	std::string webSocketKey{};    ///< Sec-WebSocket-Key when it asks for a WebSocket (version 13); else empty.

	/// A header's value.
	/// @param name Its name, in lower case.
	/// @return It; empty if it isn't there. The last one's, when it is there twice.
	[[nodiscard]] std::string_view header(std::string_view name) const noexcept;
	/// Whether a header is there.
	/// @param name Its name, in lower case.
	/// @return true if so.
	[[nodiscard]] bool has(std::string_view name) const noexcept;
};

/// Whom a request comes from.
struct Client {
	std::string address{}; ///< As it is counted: an IPv6 address is its /64 network.
	bool secure = false;   ///< Whether people reach the server over TLS (Entry::url).
};

/// A request as a route's handler sees it.
struct Call {
	std::string method{}; ///< The request's; "HEAD" also reaches a route of GET, and its body is left out.
	std::string path{};   ///< The path, as sent.
	std::string host{};   ///< The name the server was asked by, which is one of its own; with the port if there is one.
	std::map<std::string, std::string, std::less<>> parameters{}; ///< The path's, by name, decoded.
	std::string query{};                                          ///< The query, as sent (queryFields() decodes it).
	std::map<std::string, std::string, std::less<>> headers{};    ///< Those the route declares, by lower-case name.
	std::map<std::string, std::string, std::less<>> cookies{};    ///< Those the route declares, by name.
	std::string body{};                                           ///< The body, at most the route's own limit.
	bool form = false;        ///< Whether the body is a form's (application/x-www-form-urlencoded).
	bool wantsEvents = false; ///< Whether it asks for an event stream (Accept: text/event-stream).
	std::string lastEvent{};  ///< Last-Event-ID: where a stream that comes back was; empty at first.
	std::string knownTags{};  ///< If-None-Match, for knows().
	bool crossOrigin = false; ///< Whether it comes from a page of another website, one the server names.
	Client client{};          ///< Whom it comes from.

	/// Whether the caller has an answer already, so that a handler can say so (304) before it makes it. An answer with
	/// that tag becomes a 304 by itself.
	/// @param tag The answer's tag, with its quotes.
	/// @return true if so.
	[[nodiscard]] bool knows(std::string_view tag) const;
};

/// Whether a list of tags (If-None-Match) has one.
/// @param known The list, or "*".
/// @param tag The tag, with its quotes.
/// @return true if so.
[[nodiscard]] bool matchesTag(std::string_view known, std::string_view tag);

/// Decodes percent escapes.
/// @param text The text.
/// @param plusIsSpace Whether "+" is a space, as in a query and a form.
/// @return It decoded; nothing if an escape is malformed, or it isn't UTF-8 then.
[[nodiscard]] std::optional<std::string> percentDecoded(std::string_view text, bool plusIsSpace = false);

/// The fields of a query or of a form's body, decoded.
/// @param text The text ("a=1&b=2").
/// @return They, in order; nothing if one is malformed, or there are more than 256.
[[nodiscard]] std::optional<std::vector<Header>> queryFields(std::string_view text);

/// A field of a query or of a form's body.
/// @param text The text.
/// @param name The field's name.
/// @return Its value, decoded; nothing if it isn't there or anything is malformed.
[[nodiscard]] std::optional<std::string> queryField(std::string_view text, std::string_view name);

/// A cookie's value.
/// @param cookies The Cookie header.
/// @param name The cookie's name.
/// @return Its value; empty if it isn't there, or is there twice (somebody else set one of them).
[[nodiscard]] std::string cookieNamed(std::string_view cookies, std::string_view name);

} // namespace affresco::http
