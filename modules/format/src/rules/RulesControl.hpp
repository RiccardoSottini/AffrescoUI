#pragma once

/// @file
/// @brief The control scan of format::Rules: what in a document can control changes (accept, revert, patch, ...) or
/// reach the outside world, which a revision may never add or alter, so that no author can approve itself.

#include "affresco/core/Json.hpp"

#include "ProgramRules.hpp"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace affresco::format {

/// @brief Collects what in a document can control changes or reach the outside world, to compare before and after a
/// revision: every control step, and every reference to an action that may run one, each with its trigger.
/// @param doc The document.
/// @param granted The host's actions its points pass on (grantedActions()).
/// @return The findings as text, sorted.
[[nodiscard]] std::vector<std::string> controlsIn(const json& doc, const std::set<std::string, std::less<>>& granted);

/// @brief What controlsIn() finds in a document's "state" alone: its values never run, so only an image dialog's
/// object counts, and what it finds there depends on nothing else. Of two documents equal but for their state,
/// controlsIn() gives the same exactly when this does.
/// @param doc The document.
/// @return The findings as text, sorted.
[[nodiscard]] std::vector<std::string> stateControlsIn(const json& doc);

/// @brief Finds a definition of a program that a change alters while it reaches a control or a review step, before or
/// after: as a JSON action holding one, its text may not change, arguments included (`(signIn "other")`), nor may it
/// go, nor may what it calls come to mean something else (its text then reaching none). Only a definition that runs
/// code counts: a view, a screen or a section's definition builds a tree, judged as any. Nor may a change add, alter or
/// take away a definition named like a control or a review step, which the code calling that name runs instead of the
/// step.
/// @param before The document before.
/// @param after The document after.
/// @param granted The host's actions its points pass on.
/// @return Its address, `file/name`, or nothing.
[[nodiscard]] std::optional<std::string> alteredControlDefinition(const json& before, const json& after,
                                                                  const std::set<std::string, std::less<>>& granted);

/// @brief What the scan finds in some of a document's actions, and what it found out on the way.
struct ControlFindings {
	std::map<std::string, std::vector<std::string>> findings; ///< For each action asked about, what may control.
	std::set<std::string> control;                            ///< The document's actions that may run a control step.
	ProgramReach program;                                     ///< What its program can do.
};

/// @brief What may run a control or a review step in some of a document's actions, as controlsIn() finds it: lines
/// like `actions.save.do: {"accept": ...}`, `...: run "x"`, `...: lisp "f"`, `...: use "c" with parameters that may
/// control`.
/// @param doc The document (built: with its program, if it has one).
/// @param names The actions asked about; one the document doesn't have is left out.
/// @return The findings.
[[nodiscard]] ControlFindings controlFindings(const json& doc, const std::vector<std::string>& names);

} // namespace affresco::format
