#pragma once

/// @file
/// What a browser asks a served app's web server: a request's head, read with bounds, and the answers. Pure functions,
/// fuzzed (tests/fuzz/web_request.cpp): every byte comes from whoever can reach the server.

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::server {

/// The longest request head (its request line and headers); a longer one is refused with 431.
inline constexpr std::size_t maxRequestHeadBytes = std::size_t{16} << 10;
/// The most header lines a request may have.
inline constexpr std::size_t maxRequestHeaders = 96;
/// The longest body: the sign-in form's.
inline constexpr std::size_t maxRequestBodyBytes = std::size_t{8} << 10;

/// A request, or why it is refused.
struct HttpRequest {
	int status = 0;                     ///< 0 if it may go on, else the HTTP status of the refusal.
	std::string method;                 ///< "GET", "HEAD" or "POST".
	std::string path;                   ///< The target without its query, as sent: nothing is decoded.
	std::string query;                  ///< What follows its first "?", as sent.
	std::string host;                   ///< Host, in lower case.
	std::string origin;                 ///< Origin, or empty.
	bool hasOrigin = false;             ///< Whether there is one.
	std::string cookies;                ///< Cookie, as sent (cookieNamed()).
	std::string languages;              ///< Accept-Language.
	std::string agent;                  ///< User-Agent; never logged.
	std::string knownTag;               ///< If-None-Match.
	std::string forwardedFor;           ///< The last address of X-Forwarded-For: what the nearest proxy saw.
	std::string site;                   ///< Sec-Fetch-Site.
	std::optional<bool> dark;           ///< Sec-CH-Prefers-Color-Scheme; nothing if the browser didn't say.
	std::optional<bool> mobile;         ///< Sec-CH-UA-Mobile; nothing if the browser didn't say.
	std::vector<std::string> encodings; ///< Accept-Encoding: those it takes, in lower case, without their weights.
	std::size_t bodyBytes = 0;          ///< Content-Length.
	bool form = false;                  ///< Whether the body is a form's (application/x-www-form-urlencoded).
	bool keepAlive = true;              ///< Whether the connection may take another request.
	bool upgrade = false;               ///< Whether it asks for a WebSocket (version 13).
	std::string webSocketKey;           ///< Sec-WebSocket-Key.
};

/// Where a request's head ends.
/// @param bytes The bytes received so far.
/// @return The offset just past its blank line, or nothing if it hasn't come yet.
[[nodiscard]] std::optional<std::size_t> requestHeadEnd(std::string_view bytes) noexcept;

/// Reads a request's head. It refuses (status) a malformed one, one without exactly one Host, two of any header that
/// must be alone, a body with a Transfer-Encoding or too long, and a method that isn't one of the three.
/// @param head The head, up to and with its blank line.
/// @return What it says, or the refusal.
[[nodiscard]] HttpRequest parseRequest(std::string_view head);

/// A cookie's value.
/// @param cookies The Cookie header.
/// @param name The cookie's name.
/// @return Its value; empty if it isn't there, or is there twice (somebody else set one of them).
[[nodiscard]] std::string cookieNamed(std::string_view cookies, std::string_view name);

/// A field of a form's body (application/x-www-form-urlencoded).
/// @param body The body.
/// @param name The field's name.
/// @return Its value, decoded; nothing if it isn't there or is malformed.
[[nodiscard]] std::optional<std::string> formField(std::string_view body, std::string_view name);

/// The language to answer in: the first the browser prefers that there is, by its whole tag, then by its language
/// alone.
/// @param accepted The Accept-Language header.
/// @param offered The languages there are ("en", "fr", "pt-BR"); the first is the default.
/// @return One of @p offered; empty if there is none.
[[nodiscard]] std::string languageFor(std::string_view accepted, const std::vector<std::string>& offered);

/// The answer to a request.
struct HttpAnswer {
	int status = 200;                                           ///< The HTTP status.
	std::string type{};                                         ///< Content-Type; empty for none.
	std::shared_ptr<const std::string> body{};                  ///< The body; null for none.
	std::string encoding{};                                     ///< Content-Encoding of the body; empty for none.
	std::string cache = "no-store";                             ///< Cache-Control.
	std::string tag{};                                          ///< ETag, with its quotes; empty for none.
	std::vector<std::pair<std::string, std::string>> headers{}; ///< Others: names and values this program wrote.
};

/// The status line and headers of an answer, with those every answer has (nosniff, no referrer, no framing, a policy
/// that allows nothing unless the answer has its own).
/// @param answer The answer.
/// @param keepAlive Whether the connection stays open after it.
/// @return The bytes, up to and with the blank line.
[[nodiscard]] std::string answerHead(const HttpAnswer& answer, bool keepAlive);

/// A plain answer that says only its status.
/// @param status The HTTP status.
/// @return The answer.
[[nodiscard]] HttpAnswer plainAnswer(int status);

} // namespace affresco::server
