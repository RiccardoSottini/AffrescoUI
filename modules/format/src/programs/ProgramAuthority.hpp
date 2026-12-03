#pragma once

/// @file
/// @brief What a step needs of whoever reaches it from a program, and who that is: the person, the app's own file, a
/// feature or nobody; and AuthorityScope, which sets who the steps now running come from (SECURITY.md, "The Lisp
/// language"). Programs.hpp includes it.

#include "StepAuthority.hpp"

#include "affresco/core/Json.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace affresco::format {

struct Engine;

/// @brief What a step may need of whoever reaches it from a program.
enum class StepKind : std::uint8_t {
	None,    ///< Not a step.
	Free,    ///< Any author's code may run it: what a revision could add to a handler.
	Control, ///< Controls changes or reaches outside the screen: only the person's and the app's file's code.
	Review,  ///< Decides on changes: that code, and only from the person's own input.
};

/// @brief What a step needs. A step this file doesn't name as free or review is a control step, so a new one is refused
/// until someone says otherwise.
/// @param name The step's key.
/// @return Its kind; StepKind::None if it isn't a step.
[[nodiscard]] StepKind stepKind(std::string_view name);

/// @brief Tells whether a control step that a capability gates is judged by what it uses, as JSON's revision rules
/// judge it, rather than by who runs it: `invoke`, `request` and `subscribe` naming their method or operation written
/// out (a revision that writes one is checked against what the screen declares, and reviewed by the person when it
/// writes or runs: ServiceRules.cpp), and `image` short of a file dialog (RulesControl.cpp).
/// @param step The step's key.
/// @param name What it names, written out: the method, or the image's operation; empty if it isn't.
/// @return true if so.
[[nodiscard]] bool judgedByUse(std::string_view step, std::string_view name);

/// @brief The step a word of the language runs: its own name, but for those the language has for something else.
/// @param word The word.
/// @return The step's key.
[[nodiscard]] std::string_view stepOfWord(std::string_view word) noexcept;

/// @brief Tells whether an author's code has the authority of the person: the app's own file, or the person.
/// @param author The author: a commit's, as VersionControl::programAuthors() gives it.
/// @return true if it has.
[[nodiscard]] bool isPersonsAuthor(std::string_view author) noexcept;

/// @brief Who a program's entry that nobody is credited with counts as: no one, with the least authority.
inline constexpr std::string_view unknownAuthor = "unknown";

/// @brief The author a feature's definitions run as: `feature:<name>`, a revision's authority, whoever installed it.
/// @param feature The feature.
/// @return The author.
[[nodiscard]] std::string featureAuthor(std::string_view feature);

/// @brief Tells whether a feature's code may run a step: the flow, writes written out under `state.<feature>`, and
/// running its own commands, its own definitions and `app.<need>`.
/// @param key The step's key.
/// @param value Its value: the path or the name it is given.
/// @param feature The feature.
/// @return Whether it may.
[[nodiscard]] bool featureMayRun(const std::string& key, const json& value, const std::string& feature);

/// @brief The feature an author of running code is (featureAuthor()).
/// @param author The author.
/// @return The feature's name; empty for any other author.
[[nodiscard]] std::string_view featureOfAuthor(std::string_view author) noexcept;

/// @brief Credits each entry of a feature's files (`features/<name>/...`, lisp::effectiveProgram()) to the feature,
/// except one version control credits to the app's file (`"file"`) of a feature the document has no installed record
/// of (installedFeature()): what the app's own file shipped is the app's own code.
/// @param source The document, as versioned.
/// @param section The program.
/// @param authors `{file: {name: author}}`, changed.
void creditFeatures(const json& source, const json& section, json& authors);

/// @brief Tells why a text can't be shown to the person as it is, if it can't: a character that draws nothing, or moves
/// what is drawn around it, would let a question show other than what runs (ProgramEvaluate.cpp).
/// @param text The text, UTF-8.
/// @return Why; std::nullopt if every character of it shows.
[[nodiscard]] std::optional<std::string> hiddenCharacter(std::string_view text);

/// @brief Who the steps now running come from, for a piece of work that runs after them to keep (a timer, a call's
/// callbacks, a sound's actions): restored around it with an AuthorityScope, running later lends it nothing.
/// @param engine The runtime.
/// @return A copy of the authority now, or std::nullopt for the screen's own steps.
[[nodiscard]] KeptAuthority keptAuthority(const Engine& engine);

/// @brief Sets who the steps now running come from, as long as it lives. Work a peer's run scheduled is judged by
/// its effect when it ends, as the run was (RunControl::stateDenial()): a change of the state refused so is put back.
class AuthorityScope {
public:
	/// @brief Sets it.
	/// @param engine The runtime.
	/// @param authority Who, or nullptr for none: the screen's own steps.
	/// @param judged Whether the work of a run is judged by its effect here; false for the run itself, which judges it.
	AuthorityScope(Engine& engine, const StepAuthority* authority, bool judged = true);
	/// @brief Sets what a piece of later work kept (keptAuthority()).
	/// @param engine The runtime.
	/// @param kept What it kept; outlives the scope.
	AuthorityScope(Engine& engine, const KeptAuthority& kept) : AuthorityScope(engine, kept ? &*kept : nullptr) {}
	/// @brief Puts back what it was.
	~AuthorityScope();
	AuthorityScope(const AuthorityScope&) = delete;
	AuthorityScope& operator=(const AuthorityScope&) = delete;
	AuthorityScope(AuthorityScope&&) = delete;
	AuthorityScope& operator=(AuthorityScope&&) = delete;

private:
	Engine& engine_;                                ///< The runtime.
	const StepAuthority* outer_;                    ///< What it was.
	std::shared_ptr<const StepAuthority::Run> run_; ///< The run whose scheduled work is judged here, or null.
	json before_;                                   ///< The state when that work began.
};

} // namespace affresco::format
