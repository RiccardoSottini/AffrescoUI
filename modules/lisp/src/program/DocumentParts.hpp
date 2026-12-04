#pragma once

/// @file
/// @brief What the files of documents that hold programs share (Document.cpp, DocumentKeywords.cpp and
/// DocumentOrigins.cpp).

#include <affresco/lisp/Interpreter.hpp>
#include <affresco/notation/Lexer.hpp>

#include <cstddef>
#include <string>

namespace affresco::lisp {

/// @brief How many sections' builds a thread keeps: a revision judges two, a proposal's rebase two more.
inline constexpr std::size_t keptBuilds = 4;

/// @brief An error about a definition, with no place in a file.
/// @param name The definition's address.
/// @param message What is wrong.
/// @return The error.
LispError problemIn(const std::string& name, const std::string& message);

/// @brief Moves past one form.
/// @param lexer The lexer.
/// @param first The form's first token.
/// @param where The entry's address, for errors.
/// @return Where the form ends.
/// @throws LispError If the text ends first, or a closing bracket stands for a form.
std::size_t formEnd(notation::Lexer& lexer, notation::Token first, const std::string& where);

} // namespace affresco::lisp
