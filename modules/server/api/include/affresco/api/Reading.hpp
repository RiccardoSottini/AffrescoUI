#pragma once

/// @file
/// A request over HTTP as a call of the server (RFC 0009 section 6.1): its texts read as the types its arguments have.
/// No socket and no server: what somebody sent in, a call or a refusal out. Nothing in it is evaluated.

#include <affresco/http/Request.hpp>
#include <affresco/server/Answer.hpp>
#include <affresco/server/Definition.hpp>

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace affresco::api {

/// The longest `pull` a query's address holds, in bytes.
inline constexpr std::size_t maxPullBytes = 4096;
/// How far a `pull` goes through references.
inline constexpr int maxPullLevels = 16;

/// A value that was read, or why it couldn't be.
template <class Value> using Read = std::variant<Value, server::Refusal>;

/// Reads what to take of an answer: `state,total,lines(count,dish(name))`.
/// @param text The text.
/// @return It as a call says it: `["state","total",{"lines":["count",{"dish":["name"]}]}]`.
[[nodiscard]] Read<json> readPull(std::string_view text);

/// Reads a text as a value of a type: `3`, `true`, `main`; a list, a map and an object are JSON.
/// @param type The type. @param text The text. @param at Its place, for the refusal.
/// @return The value. Whether it is within the type's bounds isn't looked at (Server::checkShape()).
[[nodiscard]] Read<json> readValue(const data::Field& type, const std::string& text, const std::string& at);

/// Reads the fields of a query's address, or of a form.
/// @param text They, as sent: `course=main&limit=3`.
/// @param arguments What they may be.
/// @param at Their place, for the refusal: `with`.
/// @param strict Whether a field that isn't an argument is refused; else it is left out.
/// @return The values, by name.
[[nodiscard]] Read<json> readFields(std::string_view text, const std::vector<server::Argument>& arguments,
                                    const std::string& at, bool strict);

/// Reads a query: `GET /api/menu?course=main&pull=name,price`.
/// @param call The request. @param name The query. @param arguments Its arguments.
/// @return The call, a read; a watch when the request asks for an event stream.
[[nodiscard]] Read<server::Request> readQuery(const http::Call& call, const std::string& name,
                                              const std::vector<server::Argument>& arguments);

/// Reads a command: `POST /api/placeOrder`, with `Idempotency-Key` and its arguments as a JSON object.
/// @param call The request; its route declares `idempotency-key` and `traceparent`.
/// @param name The command.
/// @return The call.
[[nodiscard]] Read<server::Request> readRun(const http::Call& call, const std::string& name);

/// The trace a request is part of. @param call The request; its route declares `traceparent`.
/// @return The trace's id, or "" if it names none that can be read.
[[nodiscard]] std::string traceOf(const http::Call& call);

/// The version a stream that comes back has seen (`Last-Event-ID`).
/// @param lastEvent What it says: `4812-9f2c41d0`, or `4812`.
/// @param commit The commit of the program that answers now.
/// @return It, or std::nullopt if there is none, or another program gave it: then it is answered whole.
[[nodiscard]] std::optional<std::uint64_t> sinceOf(std::string_view lastEvent, std::string_view commit);

} // namespace affresco::api
