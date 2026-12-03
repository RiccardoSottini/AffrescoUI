#pragma once

/// @file
/// @brief What the files of the definition forms share (Definitions.cpp and DefinitionsData.cpp): reading a form's
/// parts, and what compiles a definition once it is needed.

#include "compiler/Compiler.hpp"
#include "machine/Machine.hpp"

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::lisp {

/// @brief Reports a problem with a definition form.
/// @param form The form.
/// @param definition The definition's name, if known.
/// @param message What is wrong.
/// @throws LispError Always.
[[noreturn]] void failDefinition(const Value& form, const std::string& definition, const std::string& message);

/// @brief Where a definition form's docstring would be: a string, not the last item, at an index.
/// @param form The form.
/// @param at The index.
/// @return Its text, or "" if there is none.
std::string docAt(const Value& form, std::size_t at);

/// @brief Where a definition form's items go on after its docstring, even an empty one.
/// @param form The form.
/// @param at Where the docstring would be.
/// @return The index after it, or @p at if there is none.
std::size_t pastDoc(const Value& form, std::size_t at);

/// @brief Makes `(name items...)` with a form's place.
/// @param machine The machine.
/// @param name The head.
/// @param items The rest.
/// @param place The place.
/// @return The list.
Value listOf(Machine& machine, std::string_view name, std::vector<Value> items, Place place);

/// @brief The `:key value` options of a definition form, as a map.
/// @param machine The machine.
/// @param form The form.
/// @param at Where they start; set to past them.
/// @param definition Its name, for an error.
/// @return The map.
Value optionsOf(Machine& machine, const Value& form, std::size_t& at, const std::string& definition);

/// @brief Makes what compiles a closure of a function form into a global.
/// @param machine The machine.
/// @param global The global.
/// @param form The function form: `(any name doc? [params] body...)`.
/// @param context Who the code belongs to.
/// @return What compiles it.
std::function<void()> compileFunctionInto(Machine& machine, Global& global, const Value& form, CompileContext context);

/// @brief Makes what compiles a `def`'s value into a global: worked out when it is first read.
/// @param machine The machine.
/// @param global The global.
/// @param form The value's form.
/// @param context Who the code belongs to.
/// @return What compiles it.
std::function<void()> compileValueInto(Machine& machine, Global& global, const Value& form, CompileContext context);

/// @brief Sets a global waiting to be compiled.
/// @param global The global.
/// @param pending What compiles it.
/// @param macro Whether it is a macro.
void setPending(Global& global, std::function<void()> pending, bool macro);

} // namespace affresco::lisp
