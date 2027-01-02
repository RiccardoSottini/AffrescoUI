#pragma once

/// @file
/// Whether a document can be answered by a schema (the GraphQL specification's section 5), and what of the server's
/// program it uses. What it asks for is counted with its fragments put in, and bounded, before it is looked at.

#include "affresco/graphql/Document.hpp"
#include "affresco/graphql/Error.hpp"
#include "affresco/graphql/Schema.hpp"

#include <set>
#include <string>
#include <vector>

namespace affresco::graphql {

/// Checks a document.
/// @param document The document.
/// @param schema The schema.
/// @return What is wrong with it, at most Limits::errors; nothing if it can be answered.
[[nodiscard]] std::vector<Error> validate(const Document& document, const Schema& schema);

/// What an operation uses of the server's program: a review says who is touched by a change with it (RFC 0009 section
/// 10.2).
/// @param document A document that validate() found nothing wrong with.
/// @param schema The schema.
/// @return Places in the server's document, sorted: `/models/dishes/fields/price`, `/queries/menu/arguments/course`.
[[nodiscard]] std::set<std::string> partsUsed(const Document& document, const Schema& schema);

} // namespace affresco::graphql
