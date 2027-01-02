#pragma once

/// @file
/// What a step needs of whoever reaches it from a program, and who that is: the person, the app's own file, a
/// feature or nobody; and AuthorityScope, which sets who the steps now running come from (SECURITY.md, "The Lisp
/// language"). Programs.hpp includes it.

#include "Mirror.hpp"
#include "StepAuthority.hpp"
#include "StepKinds.hpp"

#include "affresco/core/Json.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace affresco::format {

struct Engine;

/// Whether a control step runs as any other step because it is judged by what it uses (judgedByUse()). What follows
/// from another device's write uses no service and no connection: nobody reviewed the values it brings.
/// @param step The step's key.
/// @param name What it names, written out.
/// @param ran Every author whose code led to it.
/// @return true if so.
[[nodiscard]] bool freeByUse(std::string_view step, std::string_view name, std::span<const std::string> ran);

/// Credits each entry of a feature's files to the feature, except one version control credits to the app's file
/// (`"file"`) of a feature the document has no installed record of (installedFeature()): what the app's own file
/// shipped is the app's own code. A feature's files are `features/<name>/...` (lisp::effectiveProgram()).
/// @param source The document, as versioned.
/// @param section The program.
/// @param authors `{file: {name: author}}`, changed.
void creditFeatures(const json& source, const json& section, json& authors);

/// Tells why a text can't be shown to the person as it is, if it can't: a character that draws nothing, or moves
/// what is drawn around it, would let a question show other than what runs (ProgramEvaluate.cpp).
/// @param text The text, UTF-8.
/// @return Why; std::nullopt if every character of it shows.
[[nodiscard]] std::optional<std::string> hiddenCharacter(std::string_view text);

/// Who the steps now running come from, for a piece of work that runs after them to keep (a timer, a call's
/// callbacks, a sound's actions): restored around it with an AuthorityScope, running later lends it nothing.
/// @param engine The runtime.
/// @return A copy of the authority now, and whether the work follows from the person.
[[nodiscard]] KeptAuthority keptAuthority(const Engine& engine);

/// Sets who the steps now running come from, as long as it lives. Work a peer's run scheduled is judged by
/// its effect when it ends, as the run was (RunControl::stateDenial()): a change of the state refused so is put back.
class AuthorityScope {
public:
	/// Sets it.
	/// @param engine The runtime.
	/// @param authority Who, or nullptr for none: the screen's own steps.
	/// @param judged Whether the work of a run is judged by its effect here; false for the run itself, which judges it.
	AuthorityScope(Engine& engine, const StepAuthority* authority, bool judged = true);
	/// Sets what a piece of later work kept (keptAuthority()).
	/// @param engine The runtime.
	/// @param kept What it kept; outlives the scope.
	AuthorityScope(Engine& engine, const KeptAuthority& kept);
	/// Puts back what it was.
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
	std::optional<Mirror::CauseScope> cause_;       ///< Whether later work follows from the person.
};

} // namespace affresco::format
