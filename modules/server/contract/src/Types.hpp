#pragma once

/// @file
/// The types a contract writes: checked when they are read, and told apart when two contracts are compared.

#include <affresco/core/Json.hpp>

#include <cstddef>
#include <string>
#include <string_view>

namespace affresco::contract {

/// Fails at a place in a contract. @param where The place: `models.dishes.fields.name`. @param message What is wrong.
/// @throws DocumentError Always.
[[noreturn]] void wrong(const std::string& where, const std::string& message);

/// Counts one more name. @param count The names so far. @param where The place.
/// @throws DocumentError If there are too many.
void countName(std::size_t& count, const std::string& where);

/// Checks a type that was read, those in it too.
/// @param type The type.
/// @param where Its place.
/// @param depth How deep it is.
/// @param count The names read so far; more are added.
/// @throws DocumentError If it isn't one.
void checkType(const json& type, const std::string& where, int depth, std::size_t& count);

/// The name of a type. @param type The type. @return `integer`; `string` if it says none.
[[nodiscard]] std::string kindOf(const json& type);
/// Whether a flag of a type is set. @param type The type. @param flag `required`. @return Whether it is.
[[nodiscard]] bool flagOf(const json& type, const char* flag);

} // namespace affresco::contract
