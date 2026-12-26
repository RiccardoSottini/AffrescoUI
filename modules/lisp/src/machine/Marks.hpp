#pragma once

/// @file
/// The marks of values a host watches (Value::marked()): what a native's result carries of its arguments' marks.

#include "affresco/lisp/Value.hpp"

#include <span>
#include <string_view>

namespace affresco::lisp {

/// The mark of what a native gave: most work their result out of all they were given, so it is marked whole when an
/// argument is, or holds what is; those that only place their arguments' items elsewhere (`conj`, `first`, `assoc`)
/// keep each item's own.
/// @param name The native.
/// @param arguments What it was given.
/// @param result What it gave.
/// @return The result, marked.
[[nodiscard]] Value carried(std::string_view name, std::span<const Value> arguments, const Value& result);

} // namespace affresco::lisp
