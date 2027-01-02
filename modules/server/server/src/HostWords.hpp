#pragma once

/// @file
/// The words a server gives its program besides the language's: what `check` knows of them, and the runtime defines
/// (Host.cpp).

#include <array>
#include <string_view>

namespace affresco::server {

/// The functions. `%read` reads `viewer.table`, `data.menu`, `it.state` and `was.state`.
inline constexpr std::array<std::string_view, 18> hostWords = {
    "%read", "record", "insert", "update-record", "delete", "publish", "enqueue",  "start", "run",
    "now",   "today",  "hour",   "refuse",        "log",    "request", "step-key", "%step", "deleted?"};

/// The bare words the program reads through `%read`.
inline constexpr std::array<std::string_view, 4> hostVariables = {"viewer", "data", "it", "was"};

/// What `:may` says besides a command's name, in a rule and in a grant: no definition is called so, or whoever may
/// only read, or only propose, could run a command of that name.
inline constexpr std::array<std::string_view, 3> mayWords = {"read", "run", "propose"};

/// The macros, in the language: a workflow's step is two functions, what it does and how it is taken back.
inline constexpr std::string_view hostMacros = R"lisp(
(defmacro step "One step of a workflow, remembered once it is done." [name about body & options]
  (let [undo (second options)]
    `(%step ~(str name) (fn [] ~body) ~(if (or (nil? undo) (= undo :none)) nil `(fn [~'it] ~undo)))))
)lisp";

} // namespace affresco::server
