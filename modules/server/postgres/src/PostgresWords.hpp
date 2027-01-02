#pragma once

/// @file
/// The statements other modules write, in PostgreSQL's words. They are constants of the engine, or made of them, never
/// what a person or a program gave: only the few forms they use are known here.

#include <string>
#include <string_view>

namespace affresco::postgres {

/// A statement with its parameters as PostgreSQL numbers them: `?3` is `$3`, and the n-th `?` is `$n`. What is between
/// quotes stays. @param text The statement. @return It.
[[nodiscard]] std::string numbered(std::string_view text);
/// Statements that make tables, with PostgreSQL's types: INTEGER holds 64 bits, `INTEGER PRIMARY KEY` numbers its rows,
/// TEXT compares by its bytes. @param text They. @return They.
[[nodiscard]] std::string tablesOf(std::string_view text);
/// Whether statements make tables. @param text They. @return true if the first is a CREATE.
[[nodiscard]] bool makesTables(std::string_view text);

} // namespace affresco::postgres
