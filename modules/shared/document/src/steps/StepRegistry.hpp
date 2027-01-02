#pragma once

/// @file
/// format::StepRegistry: the steps an action can have, registered by group, each group from its own file.

#include "MarkedParts.hpp"
#include "StepWords.hpp"
#include "affresco/core/Json.hpp"
#include "affresco/core/Sender.hpp"

#include "Expression.hpp"

#include <cstddef>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace affresco::format {

class Steps;

/// A step being run: the step, where it comes from, and how to read its values.
struct Running {
	Steps& steps;             ///< The runner.
	const json& step;         ///< The step.
	Sender& sender;           ///< What it comes from.
	const json& event;        ///< The event being handled.
	const Scope& locals;      ///< Variables.
	const std::string& where; ///< Its place, for errors.

	/// Evaluates a value of the step.
	/// @param value The value.
	/// @param at Its place, for errors.
	/// @return The evaluated value.
	[[nodiscard]] json value(const json& value, const std::string& at) const;
	/// Evaluates the step's value under a key.
	/// @param key The key, e.g. "to".
	/// @return The evaluated value.
	[[nodiscard]] json value(const char* key) const { return value(step[key], where + "." + key); }
	/// As value(), telling which parts of it another device wrote (DeviceMarks).
	/// @param value The value.
	/// @param at Its place, for errors.
	/// @param parts Gets them.
	/// @return The evaluated value.
	[[nodiscard]] json value(const json& value, const std::string& at, MarkedParts& parts) const;
	/// Evaluates what decides which of the app's steps run or what they reach: the name of an action, a decision's
	/// argument, what a use of a service names. None of it may be what another device wrote.
	/// @param value The value.
	/// @param at Its place, for errors.
	/// @return The evaluated value.
	/// @throws DocumentError "notAllowed: ..." if another device wrote a part of it.
	[[nodiscard]] json deciding(const json& value, const std::string& at) const;
	/// As deciding(), of the step's value under a key.
	/// @param key The key.
	/// @return The evaluated value.
	[[nodiscard]] json deciding(const char* key) const { return deciding(step[key], where + "." + key); }
	/// The marked parts of what the step made of all it read so far.
	/// @return All of it if it read any that another device wrote, else none.
	[[nodiscard]] MarkedParts told() const;
	/// Variables for the steps inside this one.
	/// @param vars They.
	/// @param parts Which parts of them another device wrote, "/<name>/..." each.
	/// @return The scope, over the step's.
	[[nodiscard]] Scope with(json vars, MarkedParts parts = {}) const;
	/// The step's variables as one scope, for work that runs later.
	/// @return It.
	[[nodiscard]] SharedScope kept() const;
	/// Writes a result at the state path under a key, with its marks.
	/// @param key The key ("into").
	/// @param result The result.
	/// @param parts Which parts of it another device wrote.
	void store(const char* key, const json& result, const MarkedParts& parts) const;
	/// The state path the step changes, for example "set": "state.count" is /count.
	/// @param key The key holding the path.
	/// @return The pointer into the state.
	[[nodiscard]] json::json_pointer target(const char* key) const;
	/// As target(), for a place that isn't written: which of its keys another device's words name isn't kept.
	/// @param key The key holding the path.
	/// @return The pointer into the state.
	[[nodiscard]] json::json_pointer place(const char* key) const;
	/// As target(), for a place that decides where the person's own input goes: nothing another device wrote may lead
	/// there, not even as a key or an index on the way.
	/// @param key The key holding the path.
	/// @return The pointer into the state.
	/// @throws DocumentError "notAllowed: ..." if something did.
	[[nodiscard]] json::json_pointer decidingTarget(const char* key) const;
	/// A list given as a path ("state.items") or as any value.
	/// @param source The path or value.
	/// @param at Its place, for errors.
	/// @return The list (not checked to be one).
	[[nodiscard]] json list(const json& source, const std::string& at) const;
	/// As list(), telling which parts of it another device wrote.
	/// @param source The path or value.
	/// @param at Its place, for errors.
	/// @param parts Gets them.
	/// @return The list.
	[[nodiscard]] json list(const json& source, const std::string& at, MarkedParts& parts) const;
	/// A duration under a key, never negative.
	/// @param key The key.
	/// @return Milliseconds, at most Scheduler::maxDelayMs; 0 for NaN.
	[[nodiscard]] double milliseconds(const char* key) const;
	/// Runs nested steps with the same sender and event.
	/// @param nested The steps.
	/// @param scope Their variables.
	/// @param at Their place.
	/// @return false if a "stop" step ended them.
	bool run(const json& nested, const Scope& scope, const std::string& at) const;
};

/// The steps run once what a step started has ended, and the variables they see.
struct Followers {
	std::shared_ptr<Scope> outcome;  ///< The variables onDone and onError see: set "result" or "error" first.
	std::function<void()> succeeded; ///< Runs onDone.
	std::function<void()> failed;    ///< Runs onError.
};

/// A step's "onDone" and "onError", to run later with the same sender and event.
/// @param s The step.
/// @return Them.
[[nodiscard]] Followers followersOf(const Running& s);

/// What is wrong with a value that decides what runs or what is reached, when another device wrote a part of it.
/// @param parts The parts another device wrote.
/// @param names The members that decide, when the others are content; std::nullopt: all of the value does.
/// @return The problem, naming the part; empty if there is none.
[[nodiscard]] std::string markedProblem(const MarkedParts& parts,
                                        const std::optional<std::vector<std::string>>& names = std::nullopt);

/// Runs a group's steps: std::nullopt for a step that isn't one of its kinds, else whether to keep going
/// (false after "stop").
using StepGroupRunner = std::optional<bool> (*)(const Running& step);

/// A group of steps run by one function, registered from its own file.
struct StepGroup {
	std::string name;              ///< The group, e.g. "state".
	std::vector<StepType> steps;   ///< Its steps, in the order the catalog lists them.
	StepGroupRunner run = nullptr; ///< Runs them.
	/// Whether the interface's modules do the work (InterfaceParts.hpp): `run` is then null in a program that holds
	/// none of them, where a step of the group fails by name.
	bool fromInterface = false;
};

/// The steps an action can have: groups registered in order, each from its own file (registerBuiltInSteps()).
///
/// A step runs in the first group, in registration order, that recognises it. Invariants: every group has a runner, but
/// for those whose work the interface does (StepGroup::fromInterface);
/// a step's name is in one group only. builtInSteps() fills one and shares it read-only. Callers: the step runner
/// (run()) and the catalog (groups()).
class StepRegistry {
public:
	StepRegistry() = default;
	StepRegistry(const StepRegistry&) = delete;
	StepRegistry& operator=(const StepRegistry&) = delete;
	StepRegistry(StepRegistry&&) = default;            ///< The types known_ points to stay where they are.
	StepRegistry& operator=(StepRegistry&&) = default; ///< As when it is made from another.
	~StepRegistry() = default;

	/// Adds a group after the others.
	/// @param group The group.
	/// @throws std::logic_error If it has no runner, or one of its steps is already registered.
	void add(StepGroup group);
	/// Runs a step in the first group that recognises it.
	/// @param step The step.
	/// @return std::nullopt if no group does, else whether to keep going.
	/// @throws DocumentError If it is a step of the interface and this program holds none of it.
	[[nodiscard]] std::optional<bool> run(const Running& step) const;
	/// Finds a kind of step.
	/// @param name Its name.
	/// @return The step, or nullptr.
	[[nodiscard]] const StepType* find(std::string_view name) const;
	/// Finds which step a step object is: the first registered that a key of it names.
	/// @param step The step.
	/// @return Its kind, or nullptr if it has none, or isn't an object.
	[[nodiscard]] const StepType* in(const json& step) const;
	/// The groups, in registration order.
	[[nodiscard]] const std::vector<StepGroup>& groups() const noexcept { return groups_; }

private:
	/// A kind of step, and how many were registered before it.
	struct Known {
		const StepType* type; ///< In groups_, where it stays: a group's list never changes.
		std::size_t position; ///< Before those registered later.
	};

	std::vector<StepGroup> groups_;                     ///< See groups().
	std::unordered_map<std::string_view, Known> known_; ///< The steps by name, which their types hold.
};

/// Registers the built-in steps, group by group, in the order they are tried.
/// @param registry The registry.
void registerBuiltInSteps(StepRegistry& registry);

/// The built-in steps, registered once and shared: they never change, so every runtime reads the same.
/// @return The registry.
[[nodiscard]] std::shared_ptr<const StepRegistry> builtInSteps();

/// set, push, remove, toggle, increment (StateSteps.cpp).
/// @param registry The registry.
void registerStateSteps(StepRegistry& registry);
/// if, forEach, while, run (FlowSteps.cpp).
/// @param registry The registry.
void registerFlowSteps(StepRegistry& registry);
/// call, emit, send, connect, patch (OutsideSteps.cpp).
/// @param registry The registry.
void registerOutsideSteps(StepRegistry& registry);
/// accept, reject, preview, endPreview, restore, revert, undo (ReviewSteps.cpp).
/// @param registry The registry.
void registerReviewSteps(StepRegistry& registry);
/// allowRun, denyRun, undoRun: the person's decisions on the commands peers run (RunSteps.cpp).
/// @param registry The registry.
void registerRunSteps(StepRegistry& registry);
/// after, debounce, animate (TimeSteps.cpp).
/// @param registry The registry.
void registerTimeSteps(StepRegistry& registry);
/// copy, log, stop, note (OtherSteps.cpp).
/// @param registry The registry.
void registerOtherSteps(StepRegistry& registry);
/// Registers the service steps: invoke, subscribe, respond (ServiceSteps.cpp).
/// @param registry The registry.
void registerServiceSteps(StepRegistry& registry);
/// Registers the sign-in steps: signIn, signOut (AuthSteps.cpp).
/// @param registry The registry.
void registerAuthSteps(StepRegistry& registry);
/// Registers the request step: ask (AskSteps.cpp, in assistant/).
/// @param registry The registry.
void registerAssistantSteps(StepRegistry& registry);

/// Registers the data steps: insert, update, delete, undoData, redoData, importCsv (data/DataSteps.cpp).
/// @param registry The registry.
void registerDataSteps(StepRegistry& registry);
/// Registers the step that runs a function of the document's program: lisp (programs/ProgramSteps.cpp).
/// @param registry The registry.
void registerProgramSteps(StepRegistry& registry);
/// Registers the steps of a running program's loop: evaluate, propose, exportChanges, runHooks.
/// @param registry The registry.
void registerLoopSteps(StepRegistry& registry);

/// Registers steps that need a window, a person or what the interface draws with (InterfaceSteps.cpp), in the order
/// given: the rules and the checker know them everywhere, and their runners are the interface's (InterfaceParts.hpp).
/// @param registry The registry.
/// @param groups The groups' names, e.g. "pick".
void registerInterfaceSteps(StepRegistry& registry, std::initializer_list<std::string_view> groups);

} // namespace affresco::format
