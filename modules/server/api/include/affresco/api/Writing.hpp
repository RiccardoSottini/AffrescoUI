#pragma once

/// @file
/// What a server says, as answers over HTTP (RFC 0009 sections 5 and 6.1): values with their version, refusals as
/// problem details (RFC 9457), and the events of a stream. No socket: a result or a refusal in, an answer out.

#include <affresco/http/Answer.hpp>
#include <affresco/http/Request.hpp>
#include <affresco/server/Answer.hpp>
#include <affresco/server/Server.hpp>

#include <string>
#include <string_view>

namespace affresco::api {

/// The HTTP status of a refusal: 422, 401, 403 or 409, 404, 413 or 429, 409, 500 (RFC 0009 section 5).
/// @param refusal It.
/// @return The status.
[[nodiscard]] int statusOf(const server::Refusal& refusal) noexcept;

/// A refusal's problem details. A place is said as the request has it: `lines[0].dish`, without `with.`.
/// @param refusal It.
/// @param path Where the binding is served: `/api`.
/// @return `{"type": "/api/rules/neverOversell", "title": ..., "kind": "rule", ...}`.
[[nodiscard]] json problemOf(const server::Refusal& refusal, std::string_view path);

/// A refusal's answer. @param refusal It. @param path Where the binding is served. @return `application/problem+json`.
[[nodiscard]] http::Answer refusedAnswer(const server::Refusal& refusal, std::string_view path);

/// A read's answer: the value, and the version it is true at. Its tag says both, so that it differs when the answer
/// does: for another viewer, another day or another program too.
/// @param result The result.
/// @return `{"value": ..., "version": 4812}`.
[[nodiscard]] http::Answer readAnswer(const server::Result& result);

/// A run's answer. @param result The result. @return `{"value": ..., "version": 4813, "undo": "u_91"}`.
[[nodiscard]] http::Answer runAnswer(const server::Result& result);

/// The id of a stream's event, which the stream comes back with: the version, and the program's commit.
/// @param version The version. @param commit The commit, or "". @return `4812-9f2c41d0`.
[[nodiscard]] std::string eventId(std::uint64_t version, std::string_view commit);

/// The first event of a watched query: its whole answer.
/// @param result The first answer. @param commit The program's commit. @return A `result`.
[[nodiscard]] http::Event firstEvent(const server::Result& result, std::string_view commit);

/// What a watch is told, as an event: `change` with a JSON Patch, a topic's own name with its fields, or `refused`
/// with the problem that ended it.
/// @param change It. @param topic The topic watched, or "" for a query. @param commit The program's commit.
/// @param path Where the binding is served.
/// @return The event.
[[nodiscard]] http::Event changeEvent(const server::Change& change, std::string_view topic, std::string_view commit,
                                      std::string_view path);

} // namespace affresco::api
