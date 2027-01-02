#pragma once

/// @file
/// What a step needs of whoever reaches it from a program, by its name alone, and what an author's name says: the
/// person's, the app's own file's or a feature's. The rules judge a program with it before it runs;
/// ProgramAuthority.hpp has who the steps now running come from.

#include "affresco/core/Json.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace affresco::format {

/// What a step may need of whoever reaches it from a program.
enum class StepKind : std::uint8_t {
	None,    ///< Not a step.
	Free,    ///< Any author's code may run it: what a revision could add to a handler.
	Control, ///< Controls changes or reaches outside the screen: only the person's and the app's file's code.
	Review,  ///< Decides on changes: that code, and only from the person's own input.
};

/// What a step needs. A step this file doesn't name as free or review is a control step, so a new one is refused
/// until someone says otherwise.
/// @param name The step's key.
/// @return Its kind; StepKind::None if it isn't a step.
[[nodiscard]] StepKind stepKind(std::string_view name);

/// Tells whether a control step that a capability gates is judged by what it uses, as JSON's revision rules
/// judge it, rather than by who runs it: `invoke`, `request` and `subscribe` naming their method or operation written
/// out (a revision that writes one is checked against what the screen declares, and reviewed by the person when it
/// writes or runs: ServiceRules.cpp), and `image` short of a file dialog (RulesControl.cpp).
/// @param step The step's key.
/// @param name What it names, written out: the method, or the image's operation; empty if it isn't.
/// @return true if so.
[[nodiscard]] bool judgedByUse(std::string_view step, std::string_view name);

/// The step a word of the language runs: its own name, but for those the language has for something else.
/// @param word The word.
/// @return The step's key.
[[nodiscard]] std::string_view stepOfWord(std::string_view word) noexcept;

/// Tells whether an author's code has the authority of the person: the app's own file, or the person.
/// @param author The author: a commit's, as VersionControl::programAuthors() gives it.
/// @return true if it has.
[[nodiscard]] bool isPersonsAuthor(std::string_view author) noexcept;

/// Who a program's entry that nobody is credited with counts as: no one, with the least authority.
inline constexpr std::string_view unknownAuthor = "unknown";

/// The author a feature's definitions run as: `feature:<name>`, a revision's authority, whoever installed it.
/// @param feature The feature.
/// @return The author.
[[nodiscard]] std::string featureAuthor(std::string_view feature);

/// Tells whether a feature's code may run a step. It may run the flow, writes written out under `state.<feature>`, and
/// its own commands, its own definitions and `app.<need>`.
/// @param key The step's key.
/// @param value Its value: the path or the name it is given.
/// @param feature The feature.
/// @return Whether it may.
[[nodiscard]] bool featureMayRun(const std::string& key, const json& value, const std::string& feature);

/// The feature an author of running code is (featureAuthor()).
/// @param author The author.
/// @return The feature's name; empty for any other author.
[[nodiscard]] std::string_view featureOfAuthor(std::string_view author) noexcept;

} // namespace affresco::format
