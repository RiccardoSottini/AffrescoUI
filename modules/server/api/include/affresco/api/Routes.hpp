#pragma once

/// @file
/// A program's own route (`defroute`, RFC 0009 section 3.6), apart from any socket and any server: what it declares,
/// what its body is given of a request, how its caller is checked, and the answer its body's value is.

#include <affresco/api/Reading.hpp>
#include <affresco/http/Answer.hpp>
#include <affresco/http/Request.hpp>
#include <affresco/server/Program.hpp>

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::api {

/// A header or a cookie a route reads.
struct WireArgument {
	std::string wire{};          ///< Its name in the request: `x-event-id`, in lower case for a header.
	server::Argument argument{}; ///< Its name in the program, and its type.
};

/// How a route's caller is checked: `(signature :header "X-Signature" :secret paymentsKey)`.
struct Verification {
	std::string header{}; ///< The header that holds the signature, in lower case.
	std::string secret{}; ///< The secret both ends know, by its name.
};

/// What a route declares.
struct RouteShape {
	std::string method{};                    ///< `POST`.
	std::string path{};                      ///< `/hooks/payments`.
	bool isPublic = false;                   ///< Whether anyone may call it.
	std::vector<std::string> roles{};        ///< Who may, when it isn't public.
	std::vector<server::Argument> inPath{};  ///< Its path's parameters.
	std::vector<server::Argument> inQuery{}; ///< Its query's fields.
	std::vector<WireArgument> headers{};     ///< Its headers.
	std::vector<WireArgument> cookies{};     ///< Its cookies.
	bool hasBody = false;                    ///< Whether it reads a body.
	std::vector<server::Argument> body{};    ///< Its body's fields.
	std::size_t bodyBytes = 0;               ///< The longest body it takes.
	std::optional<Verification> verify{};    ///< How its caller is checked, besides.
	std::optional<std::size_t> cache{};      ///< How long an answer may be kept, in seconds.
};

/// Reads what a route declares.
/// @param program The program. @param route Its `defroute`. @param sessionCookie The session's cookie, or "".
/// @return It.
/// @throws std::invalid_argument With a sentence, if it can't be served: it reads what is the engine's, its path and
/// its `:path` differ, or it is checked in a way that isn't known.
[[nodiscard]] RouteShape shapeOf(const server::Program& program, const server::Definition& route,
                                 const std::string& sessionCookie);

/// Whether a request is signed with a secret: HMAC-SHA-256 of its body, as hex, with or without `sha256=` before it.
/// @param call The request. @param verify How. @param secret The secret's value.
/// @return Whether it is, in a time that doesn't tell how much of it is right.
[[nodiscard]] bool isSigned(const http::Call& call, const Verification& verify, std::string_view secret);

/// What a route's body is given of a request: `{"method", "path", "query", "headers", "cookies", "body"}`, each with
/// what the route declares and nothing else. What it doesn't declare is left out, so that whoever calls it may send
/// more one day.
/// @param call The request. @param shape The route.
/// @return It, or why a part of it isn't as declared.
[[nodiscard]] Read<json> requestOf(const http::Call& call, const RouteShape& shape);

/// The answer a route's body gave: nothing (204), or `{:status 200 :body ... :headers {...} :cookies {...}}`. A text is
/// sent as text and anything else as JSON, unless a `Content-Type` is given.
/// @param value It. @param shape The route. @param sessionCookie The session's cookie, which no route sets.
/// @return The answer.
/// @throws DocumentError With a sentence for whoever wrote the route, if it isn't one.
[[nodiscard]] http::Answer answerOf(const json& value, const RouteShape& shape, const std::string& sessionCookie);

/// Reads how long something is kept: `30d`, `12h`, `15m`, `45s`.
/// @param text The text.
/// @return It, at most 400 days; nothing if it isn't one.
[[nodiscard]] std::optional<std::chrono::seconds> keepOf(std::string_view text);

} // namespace affresco::api
