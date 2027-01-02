#pragma once

/// @file
/// What is wrong with an operation, or why a part of it wasn't answered, as a GraphQL answer says it.

#include "affresco/graphql/Document.hpp"

#include <affresco/core/Json.hpp>
#include <affresco/server/Answer.hpp>

#include <string>
#include <vector>

namespace affresco::graphql {

/// One error.
struct Error {
	std::string message{};             ///< A sentence for a person.
	std::vector<Location> locations{}; ///< Where in the document.
	json path = nullptr;               ///< Which part of the answer: `["menu", 0, "price"]`; null for all of it.
	/// Why, in the words every binding has (RFC 0009 section 5): its kind, and the rule, the place and what to do
	/// instead.
	server::Refusal refusal{.kind = server::RefusalKind::Shape, .message = ""};

	/// The document can't be read at all, rather than not be answered (400 over HTTP, not 422).
	bool unreadable = false;

	/// It as an answer has it. @return `{"message", "locations", "path", "extensions": {"kind", ...}}`.
	[[nodiscard]] json toJson() const;
};

/// A refusal of the server's as an error. @param refusal It. @param at Where the field is asked. @param key What it is
/// answered under. @param input Whether what it was given is called `input`, not `with`.
/// @return The error.
[[nodiscard]] Error errorOf(const server::Refusal& refusal, Location at, const std::string& key, bool input);

} // namespace affresco::graphql
