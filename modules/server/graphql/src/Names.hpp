#pragma once

/// @file
/// Names of a server's program as GraphQL has them.

#include <set>
#include <string>
#include <string_view>

namespace affresco::graphql {

/// A name GraphQL takes, and that isn't one of its own: `placed-at` becomes `placedAt`.
/// @param name The name. @return It.
[[nodiscard]] std::string fieldName(std::string_view name);
/// A type's name. @param name A word: `dish`. @return `Dish`.
[[nodiscard]] std::string typeName(std::string_view name);
/// An enum value's name. @param value The value: `startedCooking`. @return `STARTED_COOKING`.
[[nodiscard]] std::string valueName(std::string_view value);
/// One of a list, from the list's name. @param name `lines`. @return `line`.
[[nodiscard]] std::string oneOf(std::string_view name);

/// Names that are given once.
class Taken {
public:
	/// Takes a name. @param name The one wanted. @return It, or with the first number that makes it a new one.
	std::string take(const std::string& name);

private:
	std::set<std::string> names_; ///< Those taken.
};

} // namespace affresco::graphql
