#pragma once

/// @file
/// What a schema says of itself: the types that describe it, and the answers to `__schema` and `__type`.

#include "Plan.hpp"
#include "affresco/graphql/Schema.hpp"

#include <string>
#include <vector>

namespace affresco::graphql {

/// The types that describe a schema. @return `__Schema`, `__Type`...
[[nodiscard]] std::vector<Type> describingTypes();
/// The fields of `Query` that describe the schema. @return `__schema` and `__type`.
[[nodiscard]] const std::vector<Field>& describingFields();
/// The directives there are. @return `include`, `skip`...
[[nodiscard]] std::vector<DirectiveType> directiveTypes();

/// Answers `__schema` or `__type`. @param schema The schema. @param step The field. @param budget Counts the answer.
/// @return Its value.
/// @throws TooMuch If it is too large.
[[nodiscard]] json described(const Schema& schema, const Step& step, Budget& budget);

/// A value as a document writes it. @param schema The schema. @param type Its type. @param value It, as the server
/// writes it. @return `[MAIN, DRINK]`.
[[nodiscard]] std::string literal(const Schema& schema, const TypeRef& type, const json& value);

} // namespace affresco::graphql
