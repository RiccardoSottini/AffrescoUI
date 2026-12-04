#pragma once

/// @file
/// @brief What the files that write a binding as an expression share (CompilerLowering.cpp and
/// CompilerLoweringCalls.cpp).

#include "compiler/Compiler.hpp"

#include <array>
#include <cstddef>
#include <span>
#include <string_view>

namespace affresco::lisp {

/// @brief An operator of the language that takes one operand, written around it: `(not x)` is `!(x)`.
struct AroundOperator {
	std::string_view word;  ///< The language's word.
	std::string_view open;  ///< What an expression writes before the operand.
	std::string_view close; ///< What it writes after.
};

/// @brief The longest a binding's text may be once its `let`s' names are written in. Each use of a name writes its
/// value again, and nested `let`s multiply that, so counting the text made bounds the compiler's work whatever the
/// input.
inline constexpr std::size_t maxBindingText = 4000;

/// @brief What a binding says of a form it can't write, which is a choice or a function's work.
inline constexpr std::string_view notAnExpression =
    "a value read while the app runs is an expression or a call of a function: define a function for this";

/// @brief The functions on each item that read only the truth of what their function gives, so that its body is a test.
/// Not `some`, which gives that value: its body is a test only where the `some` is one.
inline constexpr std::array<std::string_view, 4> testingItemFunctions = {"filter", "remove", "find", "every?"};

/// @brief Tells whether a form is a function a binding can write: `(fn [params] ...)`.
/// @param item The form.
/// @return true if it is.
bool isItemFunction(const Value& item);

/// @brief The function a binding's call names, for the tables here: its first word, with a `clojure.string` function
/// the language also has bare written bare.
/// @param called The function it calls (Compiler::calledName()).
/// @return Its word.
std::string_view tableWord(std::string_view called);

/// @brief The operator a list of one operand is, from a table.
/// @param table The table.
/// @param form The list.
/// @param head The function it calls (Compiler::calledName()), or "" for its first word.
/// @return Its entry, or null.
const AroundOperator* aroundOf(std::span<const AroundOperator> table, const Value& form, std::string_view head = "");

/// @brief Tells whether a word is what an expression calls a function or a key without quotes.
/// @param word The word.
/// @return true if it is.
bool isPlainName(std::string_view word);

} // namespace affresco::lisp
