#pragma once

/// @file
/// format::Programs: a document's live Lisp program (RFC 0005): handlers and bindings call its functions, which
/// read and change the running app only through the existing steps, each checked against who wrote the code that got
/// there (SECURITY.md, "The Lisp language").

#include "MarkedParts.hpp"
#include "Expression.hpp"
#include "ProgramAuthority.hpp"
#include "StepAuthority.hpp"
#include "TypedText.hpp"

#include "affresco/core/Json.hpp"

#include <affresco/lisp/Interpreter.hpp>
#include <affresco/lisp/Program.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace affresco {
class Sender;
} // namespace affresco

namespace affresco::format {

struct Engine;
struct StepType;
class RuntimeConsole;

/// The live program of a document: one interpreter per version of its `program` section, replaced whole when the
/// section changes, so that a removed definition goes, an undo is exact, and what a run allocates goes when it ends.
///
/// Invariants:
/// - Every primitive passes through check(), and every step reached from a program through checkStep().
/// - The authority weighed is that of every author whose code has run since the outermost call began, and those whose
///   code scheduled it: never more than the least of them.
/// - A value read for the screen (read()) runs only what reads.
/// - Nothing a function gets or gives but JSON outlives a call: a callback is a definition's name and JSON.
/// Callers: the step runner, the expression function `lisp`, the engine on a change. Main thread only.
class Programs {
public:
	/// The program of an engine's document.
	/// @param engine The runtime; outlives this object.
	explicit Programs(Engine& engine) : engine_(engine) {}

	/// Takes the document's program, if it changed: its definitions with their authors, compiled and with their
	/// values worked out, purely.
	/// @throws DocumentError If it can't be loaded: the version is refused.
	void load();
	/// Loads the document's program again, whole: who wrote its definitions is told anew.
	/// @throws DocumentError As load().
	void reload() {
		program_.reset();
		loaded_ = nullptr;
		load();
	}
	/// Changes the program now into a later version of it in place (lisp::Program::redefine()): the definitions
	/// that changed are defined again, with the authors given, those that went are taken away, and those that use
	/// either are defined again, their values worked out again. load() goes through it; an editor's "evaluate one
	/// definition" may too. Where that can't be sure to give what a new interpreter gives, it does nothing and
	/// returns false, for the caller to load a new one: a function running (it keeps the code it started with), hooks
	/// or advice, a macro changed, and the cases lisp::Program::redefine() lists. On any failure the program is the
	/// earlier version again, in a new interpreter, and it returns false.
	/// @param section The later version's `program` section.
	/// @param program The later version, built with its authors (lisp::programOf()): taken if it returns true, left as
	/// it was if not, for the caller to load.
	/// @return true if the program now is the later version.
	bool redefine(const json& section, lisp::Program& program);
	/// The most text one evaluation takes: what a file of a person's definitions takes (four of
	/// lisp::maxEntryBytes).
	static constexpr std::size_t maxEvaluatedBytes = std::size_t{4} << 20U;
	/// The file a new definition goes in when nothing names one.
	static constexpr std::string_view defaultFile = "evaluated.lisp";
	/// What an evaluated text is called in its errors: a place in such an error is one in the text.
	static constexpr std::string_view evaluatedName = "evaluated";
	/// What evaluating a text gave.
	struct Evaluated {
		std::string printed;              ///< The last form's value, as Lisp; a definition's address.
		std::optional<std::string> error; ///< What went wrong: names and kinds, no value.
		std::optional<int> proposal;      ///< The proposal it became, when the person didn't type it.
		std::vector<std::string> values;  ///< One per form, in the text's order: a definition's address, any other
		                                  ///< form's value as Lisp; none when it went wrong or became a proposal.
		std::size_t line = 0;             ///< Where the error is in the text, from 1; 0 when it has no place there.
		std::size_t column = 0;           ///< Its column, in characters, from 1; 0 when it has no place there.
	};
	/// Tells why nothing can be evaluated in the program now, if nothing can: an agent's reply is being decided,
	/// a proposal is being previewed, or there is no program. What the step `evaluate` and the console both say.
	/// @return Why; std::nullopt if a text can be evaluated.
	[[nodiscard]] std::optional<std::string> refusalToEvaluate() const;
	/// Tells whether the document has a program. @return true if it has.
	[[nodiscard]] bool hasProgram() const noexcept;
	/// Notes what the person's own keystroke did to a bound value (TypedText).
	/// @param place The value's JSON Pointer in the state.
	/// @param before What it holds.
	/// @param after What it will hold.
	void noteTyped(const std::string& place, const json& before, const json& after);
	/// Evaluates a text on the person's own press (the step `evaluate` has checked that). If they typed every
	/// form in it (TypedText): each definition becomes an entry of the program in one revision of theirs, then each
	/// other form runs for its value as code of theirs. If not, it has none of their authority: its definitions become
	/// a proposal in the name `plugin:evaluated`, and if it holds anything else, nothing happens.
	/// @param text The text.
	/// @param file The file for a definition no file has.
	/// @param sender The panel it comes from.
	/// @param event The event.
	/// @param locals The variables.
	/// @return What it gave.
	[[nodiscard]] Evaluated evaluate(const std::string& text, const std::string& file, Sender& sender,
	                                 const json& event, const Scope& locals);
	/// Tells whether a text holds a form the person didn't type, so that `evaluate` with `confirm` asks them.
	/// @param text The text.
	/// @return true if it has forms and one isn't, whole, what they typed; false for a text that can't be read, which
	/// evaluate() reports.
	[[nodiscard]] bool untyped(const std::string& text);
	/// Evaluates a text the person said yes to: as if they had typed it, this once. Two callers only, each
	/// holding the person's yes: the step `evaluate`, from their answer to the question the window drew
	/// (Window::confirm()), and the console (RuntimeConsole::evaluate()), which the host calls for an editor
	/// connection the person paired with their own press. Nothing a document, a step, a peer or a primitive runs
	/// reaches it otherwise.
	/// @param text The text, exactly as the question showed it.
	/// @param file The file for a definition no file has.
	/// @param sender The panel it comes from.
	/// @param event The event.
	/// @param locals The variables.
	/// @param origin A word added to the commit's message in brackets (e.g. "editor"); "" for none.
	/// @param fromEditor The console's: a definition named like a control or a review step is refused, as an agent's
	/// is (only the app's file defines one), since an editor's text may hold what someone else wrote.
	/// @return What it gave.
	[[nodiscard]] Evaluated evaluateConfirmed(const std::string& text, const std::string& file, Sender& sender,
	                                          const json& event, const Scope& locals, std::string_view origin = {},
	                                          bool fromEditor = false);
	/// Remembers the question the window asks for an evaluation, so that it goes with the runtime.
	/// @param id Window::confirm()'s id; 0 for none.
	void setQuestion(std::uint64_t id) noexcept { question_ = id; }
	/// Takes the question away unanswered, if one is asked: the runtime is going.
	void dismissQuestion();
	/// Runs the functions of a hook point, each sealed and on its share of the budget (ProgramExtensions.cpp).
	/// @param hook The hook.
	/// @param arguments What they are given, if their authors may see it.
	/// @param sender The panel it comes from.
	/// @param event The event.
	/// @param locals The variables.
	/// @param where Its place, for errors.
	/// @param parts Which parts of the arguments another device wrote, "/<position>/..." each.
	void runHooks(const std::string& hook, std::vector<json> arguments, Sender& sender, const json& event,
	              const Scope& locals, const std::string& where, const MarkedParts& parts = {});
	/// Tells whether an action of the document that isn't a function has advice.
	/// @param name The action.
	/// @return true if it has; always false for a document without a program.
	[[nodiscard]] bool advisesAction(std::string_view name) const;
	/// Runs an action with its advice.
	/// @param name The action.
	/// @param sender The panel it comes from.
	/// @param event The event.
	/// @param locals The variables.
	/// @param body What the action does.
	void runAdvised(const std::string& name, Sender& sender, const json& event, const Scope& locals,
	                const std::function<void()>& body);
	/// Tells whether a name is a function of the program, which a handler may run by name.
	/// @param name The name.
	/// @return true if it is; always false for a document without a program.
	[[nodiscard]] bool defines(std::string_view name) const;
	/// Runs a function for a handler, its parameters taken by name from the variables, `event` from the event.
	/// @param name The function.
	/// @param sender The panel it comes from.
	/// @param event The event.
	/// @param locals The variables.
	/// @param where Its place, for errors.
	/// @throws DocumentError If it fails, or is refused.
	void run(const std::string& name, Sender& sender, const json& event, const Scope& locals, const std::string& where);
	/// Runs a function for a handler, with its arguments.
	/// @param name The function.
	/// @param arguments Its arguments.
	/// @param sender The panel it comes from.
	/// @param event The event.
	/// @param locals The variables.
	/// @param where Its place, for errors.
	/// @param parts Which parts of the arguments another device wrote, "/<position>/..." each.
	/// @throws DocumentError If it fails, or is refused.
	void runWith(const std::string& name, std::vector<json> arguments, Sender& sender, const json& event,
	             const Scope& locals, const std::string& where, const MarkedParts& parts = {});
	/// Calls a function for a value the screen reads: nothing it reaches can have an effect.
	/// @param name The function.
	/// @param arguments Its arguments.
	/// @param locals The variables.
	/// @param event The event.
	/// @param where Its place, for errors.
	/// @return What it gives.
	/// @throws DocumentError If it fails, or tries to do anything.
	[[nodiscard]] json read(const std::string& name, std::vector<json> arguments, const Scope& locals,
	                        const json& event, const std::string& where);
	/// Refuses a step that code of a program led to, if its authors may not run it. Only called with one of them
	/// running (Engine::authority).
	/// @param step The step.
	/// @param where Its place, for the error.
	/// @throws DocumentError If they may not.
	void checkStep(const json& step, const std::string& where) const;
	/// Refuses an action the application registered, or nobody handles, if the authors running may not reach it:
	/// it is the application's code. Only called with one of them running.
	/// @param name The action.
	/// @param where Its place, for the error.
	/// @throws DocumentError If they may not.
	void checkNative(const std::string& name, const std::string& where) const;

	/// @name Features that hold programs (ProgramFeatures.cpp)
	/// A feature's definitions run as `feature:<name>`, with a revision's authority; what they reach is checked again
	/// here, the second line after composition's (FeaturePrograms.hpp).
	/// @{

	/// The feature whose code leads to the steps now running.
	/// @return Its name; empty when no feature's code does.
	[[nodiscard]] std::string featureRunning() const;
	/// Runs, for a feature's code, an action the app hands it, with neither the feature's reach nor the person's
	/// authority. `app.<need>` is the feature's `<name>.adapted.<need>`.
	/// @param feature The feature.
	/// @param need The need's name.
	/// @param run Runs the adapted action, given its name.
	void runForFeature(const std::string& feature, const std::string& need,
	                   const std::function<void(const std::string&)>& run);
	/// @}

private:
	/// Whether the live interpreter may be changed in place (the caller checks that a program is loaded): one
	/// not running anything, fewer than the changes allowed in it so far, and no hooks or advice.
	/// @return Whether it may.
	[[nodiscard]] bool redefinable() const;
	/// Refuses a step a feature's code leads to that it may not run (featureRunning()).
	/// @param step The step.
	/// @param where Its place, for the error.
	/// @throws DocumentError If it may not.
	void checkFeatureStep(const json& step, const std::string& where) const;
	/// Refuses a control or review primitive that a feature's code led to.
	/// @param primitive The primitive.
	/// @param ran The authors whose code ran (lisp::CallContext::ran), and the run's.
	/// @throws lisp::Refusal If one is a feature.
	static void checkFeatureCall(std::string_view primitive, std::span<const std::string> ran);
	/// The program the document runs: its own, and the programs of the features its composition merged.
	/// @param source The document as versioned.
	/// @return It (lisp::effectiveProgram()).
	[[nodiscard]] json runningProgram(const json& source) const;
	/// Loads a program into a new interpreter, and makes it the live one.
	/// @param section The program.
	/// @throws DocumentError If it can't be loaded.
	void loadSection(const json& section);
	/// The console evaluates as the person through runTyped() (as evaluateConfirmed() does), and looks names up
	/// in the live program: no other class gets either way in.
	friend class RuntimeConsole;
	/// Where a function is called from: what its steps and reads see.
	struct Frame {
		Sender* sender = nullptr;      ///< The panel; nullptr for a value read, which runs no step.
		const json* event = nullptr;   ///< The event.
		const Scope* locals = nullptr; ///< The variables.
	};
	class Entered;
	class Linked;
	class Seeing;
	class Reading;
	struct Share;
	/// The forms of a text, as `evaluate` takes them.
	struct FormsRead {
		std::vector<std::pair<std::string, std::string>> definitions; ///< Each definition's address and text.
		std::vector<lisp::FormAt> expressions;                        ///< The rest, in order, with their places.
		std::vector<bool> defining;                                   ///< For each form in order, whether it defines.
		std::string lastName;                                         ///< The last form's address, if it defines.
	};
	/// Sorts a text's forms into definitions and the rest: a call of a macro that defines counts as defining.
	/// @param forms The forms.
	/// @param sender The panel it comes from.
	/// @param event The event.
	/// @param locals The variables.
	/// @return What it holds.
	[[nodiscard]] FormsRead readForms(const std::vector<lisp::FormAt>& forms, Sender& sender, const json& event,
	                                  const Scope& locals);
	/// What becomes of a text the person didn't type.
	/// @param read Its forms.
	/// @param file The file for a definition no file has.
	/// @return The proposal it made, or why not.
	[[nodiscard]] Evaluated proposeUntyped(const FormsRead& read, const std::string& file);
	/// Runs a text the person typed.
	/// @param read Its forms.
	/// @param file The file for a definition no file has.
	/// @param sender The panel it comes from.
	/// @param event The event.
	/// @param locals The variables.
	/// @param origin A word added to the commit's message in brackets; "" for none.
	/// @param fromEditor Whether a definition named like a control or a review step is refused (evaluateConfirmed()).
	/// @return What it gave.
	[[nodiscard]] Evaluated runTyped(const FormsRead& read, const std::string& file, Sender& sender, const json& event,
	                                 const Scope& locals, std::string_view origin = {}, bool fromEditor = false);
	/// Evaluates a whole file of the person's definitions, as the console's "load file" (RuntimeConsole):
	/// those whose text differs from the program's land in one revision of theirs through runTyped(). Only the console
	/// calls it.
	/// @param text The file's text.
	/// @param file The file for a definition no file has.
	/// @param sender The panel it comes from.
	/// @param event The event.
	/// @param locals The variables.
	/// @param origin A word added to the commit's message in brackets; "" for none.
	/// @return What it gave: the definitions' addresses as its values.
	[[nodiscard]] Evaluated evaluateFile(const std::string& text, const std::string& file, Sender& sender,
	                                     const json& event, const Scope& locals, std::string_view origin);
	/// evaluateFile(), throwing what goes wrong.
	/// @param text The file's text.
	/// @param file The file for a definition no file has.
	/// @param sender The panel it comes from.
	/// @param event The event.
	/// @param locals The variables.
	/// @param origin A word added to the commit's message in brackets; "" for none.
	/// @return What it gave.
	/// @throws DocumentError If the text isn't a file of definitions (a LispError naming the place).
	[[nodiscard]] Evaluated evaluateFileForms(const std::string& text, const std::string& file, Sender& sender,
	                                          const json& event, const Scope& locals, std::string_view origin);
	/// What `describe-form` gives of a text: whether it reads as forms of Lisp, and what
	/// they would define. Runs nothing of it but a macro's expansion, and changes nothing.
	/// @param interpreter The interpreter running the call.
	/// @param text The text.
	/// @return `{definitions, expressions, typed}`, or null for a text that isn't one.
	[[nodiscard]] json describeForm(lisp::Interpreter& interpreter, std::string_view text);

	/// A hook's or an advice's function.
	struct ExtensionEntry {
		std::string function;             ///< The function, by name.
		std::string how;                  ///< `before`, `after` or `around`; "" for a hook.
		std::string label;                ///< How a report calls it.
		std::vector<std::string> authors; ///< Who added it: never empty.
	};
	/// The hooks and advice of one version of the program: they go with it.
	struct Extensions {
		std::map<std::string, std::vector<ExtensionEntry>, std::less<>> hooks;  ///< By hook point.
		std::map<std::string, std::vector<ExtensionEntry>, std::less<>> advice; ///< By what they join.
	};
	/// Takes one hook or advice of a new version into its table.
	/// @param interpreter Its interpreter.
	/// @param extension The hook or advice.
	/// @param table The table.
	/// @throws DocumentError If it names what isn't there.
	void addExtension(const lisp::Interpreter& interpreter, const lisp::Extension& extension, Extensions& table) const;
	/// Reads a new version's hooks and advice, and wraps the functions advised.
	/// @param interpreter Its interpreter.
	/// @throws DocumentError If one names what isn't there.
	void loadExtensions(lisp::Interpreter& interpreter);
	/// A new interpreter that has loaded a program, purely, its hooks and advice read into extensionsNext_.
	/// @param program The program.
	/// @return It.
	/// @throws DocumentError If it can't be loaded.
	[[nodiscard]] std::shared_ptr<lisp::Interpreter> loadedInterpreter(const lisp::Program& program);
	/// What a hook or advice by a stranger sees of where it is called from: only the panel.
	/// @return It.
	[[nodiscard]] Frame blindFrame() const;
	/// The share of the budget each of some sealed runs gets.
	/// @param interpreter The interpreter.
	/// @param count How many.
	/// @return It.
	[[nodiscard]] Share shareOf(const lisp::Interpreter& interpreter, std::size_t count) const;
	/// Runs a hook or `:before` or `:after` advice, sealed and on its share. What goes wrong is reported, and
	/// goes no further.
	/// @param interpreter The interpreter.
	/// @param entry It.
	/// @param joined What it joins, for the report.
	/// @param arguments What it is given, if its authors may see it.
	/// @param share Its share.
	void runSealed(lisp::Interpreter& interpreter, const ExtensionEntry& entry, const std::string& joined,
	               std::span<const lisp::Value> arguments, const Share& share);
	/// Calls a function through its `:around` advice.
	/// @param interpreter The interpreter.
	/// @param arounds The advice, innermost first.
	/// @param index How many of them are still to go.
	/// @param original The function.
	/// @param arguments Its arguments.
	/// @param open Whether the call of the advice is still going on: what it goes on with works no longer than that.
	/// @return What the outermost gives.
	lisp::Value callAround(lisp::Interpreter& interpreter, const std::vector<const ExtensionEntry*>& arounds,
	                       std::size_t index, const lisp::Value& original, const std::vector<lisp::Value>& arguments,
	                       const std::shared_ptr<bool>& open);
	/// Calls a function with all its advice.
	/// @param interpreter The interpreter.
	/// @param table The version's advice.
	/// @param target The function's name.
	/// @param original The function.
	/// @param given Its arguments.
	/// @return What it gives.
	lisp::Value callAdvised(lisp::Interpreter& interpreter, const Extensions& table, const std::string& target,
	                        const lisp::Value& original, std::span<const lisp::Value> given);
	/// Runs a hook point's functions, unless it is already running.
	/// @param interpreter The interpreter.
	/// @param hook The hook.
	/// @param arguments What they are given, if their authors may see it.
	void runHookPoint(lisp::Interpreter& interpreter, const std::string& hook, std::span<const lisp::Value> arguments);
	/// Registers what describes the program, and `run-hooks`.
	/// @param interpreter The interpreter.
	void defineLoopPrimitives(lisp::Interpreter& interpreter);
	/// What limits the code running now in what it reads: a view for each limited reader among its authors.
	/// @param interpreter The interpreter.
	/// @return The views; none for code nobody limited wrote.
	[[nodiscard]] std::vector<json> limitedViews(const lisp::Interpreter& interpreter) const;
	/// What is known of a name, unless a view doesn't show it: never a value.
	/// @param interpreter The interpreter.
	/// @param name The name.
	/// @param views The views.
	/// @return It, or null.
	[[nodiscard]] json describeName(lisp::Interpreter& interpreter, const std::string& name,
	                                const std::vector<json>& views) const;
	/// What `describe-function`, `describe-variable`, `describe-key`, `apropos`, `program-file` and
	/// `describe-form` do.
	/// @param what Which.
	/// @param interpreter The interpreter.
	/// @param arguments Its one argument.
	/// @return What it gives.
	lisp::Value describePrimitive(std::string_view what, lisp::Interpreter& interpreter,
	                              std::span<const lisp::Value> arguments);
	/// Every name holding a text that a view shows, described.
	/// @param interpreter The interpreter.
	/// @param text The text.
	/// @param views The views.
	/// @return The list.
	[[nodiscard]] json aproposOf(lisp::Interpreter& interpreter, const std::string& text,
	                             const std::vector<json>& views) const;
	/// A program's file, its entries one after another, but what a view doesn't show.
	/// @param file The file.
	/// @param views The views.
	/// @return Its text; "" for none.
	[[nodiscard]] json programFileOf(const std::string& file, const std::vector<json>& views) const;

	/// Enters a call: the outermost starts the budget of a tool that runs no event.
	/// @param frame What it is called from.
	/// @return What was running.
	Frame* enter(Frame* frame);
	/// Registers the way out: what reads, every step, the expressions' functions.
	/// @param interpreter The interpreter.
	void definePrimitives(lisp::Interpreter& interpreter);
	/// Registers the steps as primitives.
	/// @param interpreter The interpreter.
	void defineSteps(lisp::Interpreter& interpreter);
	/// Registers the expressions' functions the language doesn't have.
	/// @param interpreter The interpreter.
	void defineFunctions(lisp::Interpreter& interpreter);
	/// The choke point: refuses a primitive its authors, or what is running, may not call.
	/// @param call The call.
	/// @throws lisp::Refusal If they may not.
	void check(const lisp::CallContext& call) const;
	/// Whether authors may run a step, and now.
	/// @param what The step's name, for the reason.
	/// @param kind What it needs.
	/// @param ran The authors whose code led here.
	/// @return Why not; std::nullopt if they may.
	[[nodiscard]] std::optional<std::string> refusal(std::string_view what, StepKind kind,
	                                                 std::span<const std::string> ran) const;
	/// Makes a step from a primitive's arguments.
	/// @param type The step.
	/// @param interpreter The interpreter.
	/// @param arguments Its arguments: the step's first value; then its next, or `:key value` pairs.
	/// @param scope Holds the values that could be taken for an expression.
	/// @param fixed The step's own value when its word says it (`portal-close` is `"portal": "close"`), the first
	/// argument then going to the step's first key; null for a step's own word.
	/// @return The step.
	/// @throws lisp::Refusal If they aren't what the step takes.
	[[nodiscard]] static json stepFrom(const StepType& type, lisp::Interpreter& interpreter,
	                                   std::span<const lisp::Value> arguments, Scope& scope, const json& fixed);
	/// One of a step's values from a primitive's argument: a callback's steps where the key holds steps, else
	/// the value as it is.
	/// @param type The step.
	/// @param key The key.
	/// @param value The argument.
	/// @param interpreter The interpreter.
	/// @param scope Holds the values that could be taken for an expression.
	/// @return The step's value, or std::nullopt for nil where the key holds steps (the key is left out).
	/// @throws lisp::Refusal If the key holds steps and the value is a name or steps, not a function.
	[[nodiscard]] static std::optional<json> stepValue(const StepType& type, const std::string& key,
	                                                   const lisp::Value& value, lisp::Interpreter& interpreter,
	                                                   Scope& scope);
	/// What a primitive of a step does: makes the step from its arguments, and runs it.
	/// @param type The step.
	/// @param interpreter The interpreter.
	/// @param arguments Its arguments: the step's first value; then its next, or `:key value` pairs.
	/// @param fixed The step's own value when the word says it (stepFrom()); null for a step's own word.
	/// @return nil.
	lisp::Value runStepPrimitive(const StepType& type, lisp::Interpreter& interpreter,
	                             std::span<const lisp::Value> arguments, const json& fixed = nullptr);
	/// Puts a primitive's value in a step so that it is taken as it is, whatever text it holds: no data is ever
	/// evaluated.
	/// @param interpreter The interpreter.
	/// @param value The value.
	/// @param scope Holds it, when it could be taken for an expression.
	/// @return The step's value.
	[[nodiscard]] static json inertValue(lisp::Interpreter& interpreter, const lisp::Value& value, Scope& scope);
	/// The steps that run a named function, for a step's callback.
	/// @param interpreter The interpreter.
	/// @param function The function.
	/// @param arguments Its arguments.
	/// @param scope Holds them.
	/// @return The steps.
	/// @throws lisp::Refusal If it isn't a definition's function: a closure's values go with the event.
	[[nodiscard]] static json callbackSteps(lisp::Interpreter& interpreter, const lisp::Value& function,
	                                        std::span<const lisp::Value> arguments, Scope& scope);
	/// `%read`: the value at a path of the running app. Only a handler, which may change what it read, gets a
	/// copy (format::lookup()); a read elsewhere views the value where it lies (format::lookupInPlace()), and copies
	/// only what the path computes.
	/// @param interpreter The interpreter.
	/// @param arguments The path.
	/// @return The value, viewed.
	lisp::Value readPath(lisp::Interpreter& interpreter, std::span<const lisp::Value> arguments);
	/// An expression's function, on values.
	/// @param name Its name.
	/// @param interpreter The interpreter.
	/// @param arguments Its arguments.
	/// @return What it gives, viewed.
	lisp::Value callFunction(const std::string& name, lisp::Interpreter& interpreter,
	                         std::span<const lisp::Value> arguments);
	/// JSON read from the app, as a value: it costs what its size costs.
	/// @param interpreter The interpreter.
	/// @param value The JSON.
	/// @param parts Which parts of it another device wrote: the program's values keep their marks.
	/// @return The value.
	/// @throws lisp::LispError If the budget runs out.
	static lisp::Value viewOf(lisp::Interpreter& interpreter, json value, const MarkedParts& parts = {});
	/// JSON read from the app while a value is read for the screen, as a value viewing it where it lies, with
	/// no copy: nothing can change it until the read returns, and the read's result is its own tree. It costs what
	/// its size costs, worked out once a place per read.
	/// @param interpreter The interpreter.
	/// @param value The JSON, where it lies; it stays there until the read returns.
	/// @param parts As viewOf()'s.
	/// @return The value.
	/// @throws lisp::LispError If the budget runs out.
	lisp::Value viewInPlace(lisp::Interpreter& interpreter, const json& value, const MarkedParts& parts);
	/// Spends what a value read from the app costs: its size in bytes, and an operation per 16 of them.
	/// @param interpreter The interpreter.
	/// @param size The size.
	/// @throws lisp::LispError If the budget runs out.
	static void charge(lisp::Interpreter& interpreter, std::size_t size);
	/// The function of a name.
	/// @param interpreter The interpreter.
	/// @param name The name.
	/// @param where Its place, for errors.
	/// @return The function.
	/// @throws DocumentError If it isn't one.
	static lisp::Value functionOf(lisp::Interpreter& interpreter, const std::string& name, const std::string& where);
	/// The work budget of the running event or update.
	/// @return It.
	[[nodiscard]] WorkBudget& work() const;
	/// Runs what a primitive does outside the interpreter, which spends from the event's budget meanwhile: it
	/// may run steps, read values and call functions again.
	/// @tparam Action What it does.
	/// @param interpreter The interpreter.
	/// @param action What it does.
	/// @return What it gives.
	template <class Action> auto outside(lisp::Interpreter& interpreter, const Action& action) const {
		WorkBudget& spent = work();
		const lisp::Budget left = interpreter.budget();
		spent.operations = left.operations;
		spent.bytes = left.bytes;
		/// Gives the interpreter what is left, whatever ends the action.
		class Back {
		public:
			/// Remembers the interpreter, @p to, and the event's budget, @p from.
			Back(lisp::Interpreter& to, const WorkBudget& from) : to_(to), from_(from) {}
			/// Gives it.
			~Back() { to_.setBudget({from_.operations, from_.bytes}); }
			Back(const Back&) = delete;
			Back& operator=(const Back&) = delete;
			Back(Back&&) = delete;
			Back& operator=(Back&&) = delete;

		private:
			lisp::Interpreter& to_;  ///< The interpreter.
			const WorkBudget& from_; ///< The event's budget.
		};
		const Back back(interpreter, spent);
		return action();
	}

	Engine& engine_;                          ///< The runtime.
	std::shared_ptr<lisp::Interpreter> live_; ///< The program now; running code holds its own.
	json loaded_;                             ///< The section it was loaded from.
	std::optional<lisp::Program> program_;    ///< What live_ loaded, its entries' authors with it (redefine()).
	int redefinitions_ = 0;                   ///< Changes made in place since live_ was made: its heap only grows.
	std::size_t redefinedBytesLeft_ = 0;      ///< What they may still allocate together, of one load's budget.
	Frame* frame_ = nullptr;                  ///< What the running function is called from.
	int reading_ = 0;                         ///< Values being read: nothing but reading runs.
	/// The size of each structured value the running read viewed in place (viewInPlace()), so that a place read
	/// again is charged again without being walked again. Its keys are never dereferenced, and go when the read ends.
	std::unordered_map<const json*, std::size_t> chargedInRead_;
	mutable WorkBudget ownBudget_;                     ///< With no event or update running (a tool).
	bool ownInput_ = false;                            ///< What the person's own input asked to evaluate is running.
	std::shared_ptr<const Extensions> extensions_;     ///< The hooks and advice of live_.
	std::shared_ptr<const Extensions> extensionsNext_; ///< Those of what load() is loading.
	std::vector<std::string> hooksRunning_;            ///< The hook points being run.
	TypedText typed_;                                  ///< What the person typed themselves.
	std::uint64_t question_ = 0;                       ///< The question asked for an evaluation, if any.
};

} // namespace affresco::format
