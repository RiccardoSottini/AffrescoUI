#pragma once

/// @file
/// GraphQL over HTTP, apart from any socket and any server: a request read into what it asks for, how it wants to be
/// answered, and an answer with its status and its type.

#include "affresco/graphql/Error.hpp"
#include "affresco/graphql/Execution.hpp"

#include <affresco/core/Json.hpp>
#include <affresco/http/Answer.hpp>
#include <affresco/http/Request.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace affresco::graphql {

/// How an answer is wanted.
enum class Form : std::uint8_t {
	Graphql, ///< `application/graphql-response+json`
	Json,    ///< `application/json`: a caller older than that type.
	Events,  ///< An event stream.
	None     ///< In no way this binding has.
};

/// How a request wants to be answered. @param accept Its Accept header, or "" for none. @return The way, the first of
/// Form that it takes.
[[nodiscard]] Form formOf(std::string_view accept);

/// What a request asks.
struct Wanted {
	std::string text{};              ///< The document, or "" when it is named only.
	std::string hash{};              ///< The document's hash, in hexadecimal.
	std::string operation{};         ///< Which of its operations, or "".
	json variables = json::object(); ///< Its variables.
};

/// Why a request isn't answered: the answer it gets instead.
struct Unread {
	int status = 400; ///< The HTTP status.
	Error error{};    ///< What is wrong.
};

/// Reads a request: its address for GET, its JSON body for POST.
/// @param call The request; its route declares `content-type`.
/// @return What it asks, or why it can't be read.
[[nodiscard]] std::variant<Wanted, Unread> readRequest(const http::Call& call);

/// Something wrong with a request. @param kind What kind. @param message What, as a sentence. @param at The place.
/// @return It.
[[nodiscard]] Error wrong(server::RefusalKind kind, std::string message, std::string at);

/// An answer as it is sent: 200, or 294 when parts of it are missing.
/// @param response The answer; it has data. @param form How it is wanted.
/// @return It.
[[nodiscard]] http::Answer answerOf(const Response& response, Form form);
/// The answer to a request that wasn't tried. @param status Its status. @param errors Why. @return It.
[[nodiscard]] http::Answer untriedAnswer(int status, const std::vector<Error>& errors);
/// The answer to a request that the server refused as a whole. @param refusal Why. @return It.
[[nodiscard]] http::Answer refusedAnswer(const server::Refusal& refusal);

/// An answer as an event of a stream: `next`. @param response The answer. @return It.
[[nodiscard]] http::Event nextEvent(const Response& response);
/// The event that ends a stream: `complete`. @return It.
[[nodiscard]] http::Event lastEvent();

} // namespace affresco::graphql
