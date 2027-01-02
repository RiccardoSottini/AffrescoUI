#pragma once

/// @file
/// What is known of a step by its name alone: each is registered with the code that runs it (StepRegistry.hpp), and the
/// rules, the checker, the catalog and a program's calls read here what they need to know of one, without running it.

#include "affresco/core/Json.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::format {

/// What a step may need of whoever reaches it from a program.
enum class StepKind : std::uint8_t {
	None,    ///< Not a step.
	Free,    ///< Any author's code may run it: what a revision could add to a handler. The record steps are among them,
	         ///< as the person always reviews a revision that adds code using one (DataRules.cpp).
	Control, ///< Controls changes or reaches outside the screen: only the person's and the app's file's code.
	Review,  ///< Decides on changes: that code, and only from the person's own input.
};

/// One kind of step.
struct StepType {
	std::string name;                ///< The key that names it in a step, for example "set".
	std::vector<std::string> keys{}; ///< The other keys it reads, for example "to".
	std::string about{};             ///< One sentence: what it does.
	/// What a program's code needs to run it: a step that doesn't say is a control step, so a new one is refused until
	/// someone says otherwise.
	StepKind kind = StepKind::Control;
	/// Whether it controls changes or reaches outside the screen: a revision may never add or alter it (Rules), as it
	/// could otherwise approve itself, a feature installed by one can't hold it, and while a proposal is previewed it
	/// runs only from the user's input. Among them: `ask` and `cancelAsk`, since an agent may act on a request, which
	/// is the person's; `pick` and `unpick`, the person pointing at what an agent then reads; `fullscreen`, since a
	/// screen that fills the display could look like the system; `paste`, which reads what the person copied; `listen`,
	/// which turns their microphone on; and `portal`, which opens windows over their desktop.
	bool control = false;
	/// Whether the catalog lists it under "steps"; the review and history steps are listed under "controlSteps"
	/// only.
	bool listed = true;
	/// Whether its effect stays in the state and the records, or in what is on the screen now: undo puts back whole
	/// what a run that only used such steps changed. Any other (a sound, the clipboard, an event, a window, a service,
	/// a timer) reaches outside them.
	bool stays = false;
	/// Whether it writes the data layer's records: `then` sees `result`, `onError` sees `error`.
	bool records = false;
	/// Whether it reaches what only the home has (its programs, folders, files, servers and channels, the terminals,
	/// the sign-in, the decisions on the app's versions and runs): another device doesn't run it.
	bool homeOnly = false;
	/// Whether it decides on the app's versions and runs, or makes something for whoever does: not a visitor's, when a
	/// host shows its app to one (Runtime::allowReview()).
	bool hostOnly = false;
	/// Whether its `onError` sees an `error` of the services' kind, {code, message}.
	bool codedErrors = false;
};

/// Finds a kind of step.
/// @param name Its name.
/// @return The step, or nullptr.
[[nodiscard]] const StepType* stepNamed(std::string_view name);

/// Finds which step a step object is: the first, in the order the runner tries them, that a key of it names.
/// @param step The step.
/// @return Its kind, or nullptr if it has none, or isn't an object.
[[nodiscard]] const StepType* stepIn(const json& step);

/// Tells whether a name is a control step's (StepType::control).
/// @param name The name.
/// @return true if it is.
[[nodiscard]] bool isControlStep(std::string_view name);

/// Tells whether a name is that of a step that writes records (StepType::records).
/// @param name The name.
/// @return true if it is.
[[nodiscard]] bool isRecordStep(std::string_view name);

/// The steps that write records, in the order they are registered.
/// @return Their names.
[[nodiscard]] std::span<const std::string_view> recordSteps();

} // namespace affresco::format
