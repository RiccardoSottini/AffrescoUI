#pragma once

/// @file
/// The words of the built-in steps, as data: what the rules, the checker and the catalog know of a step without running
/// one. StepRegistry.hpp has what runs them.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::format {

struct Running;

/// Runs a group's steps: std::nullopt for a step that isn't one of its kinds, else whether to keep going
/// (false after "stop").
using StepGroupRunner = std::optional<bool> (*)(const Running& step);

/// One kind of step.
struct StepType {
	std::string name;              ///< The key that names it in a step, for example "set".
	std::vector<std::string> keys; ///< The other keys it reads, for example "to".
	/// Whether it controls changes or reaches outside the screen: a revision may never add or alter it (Rules),
	/// and while a proposal is previewed it runs only from the user's input.
	bool control = false;
	/// Whether the catalog lists it under "steps"; the review and history steps are listed under "controlSteps"
	/// only.
	bool listed = true;
};

/// The words of a built-in group of steps.
struct StepWords {
	std::string name;            ///< The group, e.g. "state".
	std::vector<StepType> steps; ///< Its steps, in the order the catalog lists them.
	bool fromInterface = false;  ///< Whether the interface's modules do the work (InterfaceParts.hpp).
};

/// The built-in groups. The order they are tried in is registerBuiltInSteps()'s.
/// @return Them.
[[nodiscard]] const std::vector<StepWords>& stepWords();

/// A built-in group's words.
/// @param group Its name.
/// @return They.
/// @throws std::logic_error If there is no such group.
[[nodiscard]] const StepWords& stepWords(std::string_view group);

/// Finds a kind of step.
/// @param name Its name.
/// @return The step, or nullptr.
[[nodiscard]] const StepType* stepNamed(std::string_view name);

} // namespace affresco::format
