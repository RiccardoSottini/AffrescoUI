#pragma once

/// @file
/// What of a change somebody is told. A review is worked out from the whole program and all of its records, so it is
/// narrowed here, once, before it is hashed, answered or listed: nobody reads through a change what they may not read.

#include <affresco/core/Json.hpp>
#include <affresco/server/Answer.hpp>
#include <affresco/server/Program.hpp>

namespace affresco::change {

/// A review as one of those who keep the app is shown it. What the records say of it, how many there are and whether
/// they fit, is told of models that they read whole: a count of what fits a new bound says what the values are.
/// Whoever decides is told all of it, which quotes no record.
/// @param running The program that runs, whose rules say what they read. @param viewer Who. @param decides Whether
/// they decide on changes. @param review It, whole. @return It, as they are shown it.
[[nodiscard]] json shownTo(const server::Program& running, const server::Viewer& viewer, bool decides, json review);

/// An answer as anyone else is told it: that the change was sent, or that it can't be made so. What was there before,
/// what the change does and why it can't be made are the program's, and the records'.
/// @param answer It, whole. @return It, in short.
[[nodiscard]] json inShort(const json& answer);

} // namespace affresco::change
