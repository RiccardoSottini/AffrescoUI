/// @file
/// format::Steps: running handlers, actions and steps; and Running, how a step reads its values.

#include "Steps.hpp"
#include "BuildLimits.hpp"
#include "Engine.hpp"
#include "Contributions.hpp"
#include "LensNodes.hpp"
#include "Settings.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

namespace affresco::format {

namespace {

/// The steps whose effect stays in the state and the records (or in what is on the screen now): what a run that
/// only used them changed, undo puts back whole. Any other step (a sound, the clipboard, an event, a window, a service,
/// a timer) reaches outside them.
constexpr auto insideSteps = std::to_array<std::string_view>(
    {"set",    "push",    "remove",    "toggle", "increment", "if",       "forEach", "while", "run",
	 "stop",   "note",    "log",       "focus",  "scrollTo",  "navigate", "edit",    "press", "lisp",
	 "cancel", "dismiss", "transform", "insert", "update",    "delete",   "runHooks"});

/// Tells whether a step's effect reaches outside the state and the records.
/// @param step The step (an object).
/// @return true if one of its keys is a step that does.
bool reachesOutside(const json& step) {
	return std::ranges::any_of(step.items(), [](const auto& item) {
		const std::string& key = item.key();
		return std::ranges::find(insideSteps, key) == insideSteps.end() && stepKind(key) != StepKind::None;
	});
}

/// Tells whether a named action is the lens layer's write, which runs only while a lens is chosen.
/// @param engine The runtime.
/// @param name The action's name.
/// @return true for `lensSet` with a lens chosen.
bool isLensWrite(const Engine& engine, std::string_view name) { return engine.lensesActive() && name == lensSetName; }

/// What a step reads of what another device wrote, told of nothing outside it: the condition of an "if" doesn't mark
/// what its branches write.
class StepMarks {
public:
	/// Starts.
	/// @param engine The runtime.
	explicit StepMarks(Engine& engine)
	    : apart_(engine.document, nullptr), reads_{.marks = &engine.deviceWrites.marks()},
	      scope_(engine.document, &reads_) {}

private:
	DocumentContext::MarkedScope apart_; ///< Keeps it from those outside.
	MarkedReads reads_;                  ///< What the step read.
	DocumentContext::MarkedScope scope_; ///< Has it told.
};

} // namespace

std::string markedProblem(const MarkedParts& parts, const std::optional<std::vector<std::string>>& names) {
	const auto decides = [&names](std::string_view part) {
		if(!names) return true;
		if(part.empty()) return !names->empty();
		const std::string_view member = part.substr(1, part.find('/', 1) - 1);
		return std::ranges::find(*names, member) != names->end();
	};
	const auto named = std::ranges::find_if(parts, decides);
	if(named == parts.end()) return {};
	return (named->empty() ? "" : "\"" + named->substr(1) + "\": ") +
	       "another device wrote this, so it can't choose what the app runs or what it reaches";
}

/* Running */

json Running::value(const json& v, const std::string& at) const {
	return format::evaluate(v, steps.engine().document.context(locals, event), at);
}

json Running::value(const json& v, const std::string& at, MarkedParts& parts) const {
	return steps.engine().document.evaluate(v, locals, event, at, parts);
}

json Running::deciding(const json& v, const std::string& at) const {
	MarkedParts parts;
	json result = value(v, at, parts);
	if(const std::string problem = markedProblem(parts); !problem.empty()) fail(at, "notAllowed: " + problem);
	return result;
}

MarkedParts Running::told() const {
	const MarkedReads* reads = steps.engine().document.marked();
	return reads && reads->any ? MarkedParts{std::string()} : MarkedParts{};
}

Scope Running::with(json vars, MarkedParts parts) const {
	Scope scope{&locals, nullptr, std::move(vars), {}, {}};
	if(!parts.empty()) scope.marks = std::make_shared<const ScopeMarks>(ScopeMarks{std::move(parts), std::nullopt});
	return scope;
}

SharedScope Running::kept() const { return snapshot(locals, steps.engine().deviceWrites.marks()); }

void Running::store(const char* key, const json& result, const MarkedParts& parts) const {
	Engine& engine = steps.engine();
	const std::string at = where + "." + key;
	const json::json_pointer pointer = target(key);
	expect::shallowEnough(result, pointerDepth(pointer), at);
	statePlace(engine.versions.state(), pointer, at) = result;
	const DocumentContext::OwnMarks own(engine.document);
	if(engine.deviceWrites.marks().active()) engine.deviceWrites.marks().wrote(pointer.to_string(), parts);
	engine.document.markStateChanged(pointer);
}

json::json_pointer Running::target(const char* key) const {
	return steps.engine().deviceWrites.marks().placed([&] { return place(key); });
}

json::json_pointer Running::place(const char* key) const {
	const std::string at = where + "." + key;
	const Context context = steps.engine().document.context(locals, event);
	// A computed place, e.g. {"toggle": "{{open}}"} in a component given "state.menuOpen"
	const std::string path = isDynamic(step[key]) ? string(value(step[key], at), at) : string(step[key], at);
	// "settings.editor.fontSize" writes the flat value in state.settings, checked by runStateStep()
	if(auto setting = settingPointer(steps.engine().versions.document(), path, at)) return std::move(*setting);
	return format::statePointer(path, context, at);
}

json::json_pointer Running::decidingTarget(const char* key) const {
	const DocumentContext& document = steps.engine().document;
	if(!document.marked()) return target(key);
	MarkedReads reads{.marks = document.marked()->marks, .choices = true};
	const DocumentContext::MarkedScope scope(document, &reads);
	json::json_pointer found = place(key);
	if(reads.any) fail(where + "." + key, "notAllowed: " + markedProblem({std::string()}));
	return found;
}

json Running::list(const json& source, const std::string& at) const {
	if(source.is_string() && !source.get_ref<const std::string&>().contains("{{"))
		return format::lookup(source.get<std::string>(), steps.engine().document.context(locals, event), at);
	return value(source, at);
}

json Running::list(const json& source, const std::string& at, MarkedParts& parts) const {
	const DocumentContext& document = steps.engine().document;
	if(!source.is_string() || source.get_ref<const std::string&>().contains("{{") || !document.marked())
		return document.marked() ? value(source, at, parts) : list(source, at);
	MarkedReads reads{.marks = document.marked()->marks};
	const DocumentContext::MarkedScope scope(document, &reads);
	json items = list(source, at);
	parts = reads.parts(true);
	return items;
}

double Running::milliseconds(const char* key) const {
	const json ms = value(key);
	const double exact = ms.is_number() ? ms.get<double>() : 0.0;
	// A timer that never runs (NaN, infinity, or past what the window's clock can tell apart) would stay for good
	if(!(exact < Scheduler::maxDelayMs)) return std::isnan(exact) ? 0.0 : Scheduler::maxDelayMs;
	return std::max(static_cast<double>(number(ms, where + "." + key)), 0.0);
}

bool Running::run(const json& nested, const Scope& scope, const std::string& at) const {
	return steps.runSteps(nested, sender, event, scope, at);
}

Followers followersOf(const Running& s) {
	const SharedScope locals = s.kept();
	auto outcome = std::make_shared<Scope>(Scope{locals.get(), locals, json::object(), {}, {}});
	auto succeeded =
	    s.steps.later(s.step.value("onDone", json::array()), s.sender, s.event, outcome, s.where + ".onDone");
	auto failed =
	    s.steps.later(s.step.value("onError", json::array()), s.sender, s.event, outcome, s.where + ".onError");
	return {std::move(outcome), std::move(succeeded), std::move(failed)};
}

/* Steps */

// Runs an event handler: an action name or inline steps. Errors are reported, never thrown into the event loop.
void Steps::handle(const json& handler, Sender& sender, const json& event, const Scope& locals,
                   const std::string& where) {
	if(const std::optional<std::string> error = attempt(handler, sender, event, locals, where)) engine_.report(*error);
}

std::optional<std::string> Steps::attempt(const json& handler, Sender& sender, const json& event, const Scope& locals,
                                          const std::string& where) {
	std::optional<std::string> error;
	engine_.mirror.enter();
	{
		const DocumentContext::BudgetScope budget(engine_.document); // the outermost handler's, shared by nested ones
		try {
			if(handler.is_string()) runNamed(handler.get<std::string>(), sender, event, locals, where);
			else runSteps(handler, sender, event, locals, where);
		} catch(const DocumentError& failure) {
			error = failure.what();
		} catch(const json::exception& failure) { // a JSON error a step didn't turn into a DocumentError
			error = where + ": " + failure.what();
		}
	}
	engine_.mirror.leave();
	engine_.deviceWrites.marks().keepRecords();
	if(engine_.document.stateChanged()) engine_.requestStateUpdate();
	return error;
}

std::function<void()> Steps::later(json steps, Sender& sender, json event, SharedScope locals, std::string where) {
	// What a program or a peer's run scheduled keeps its authors: running later lends it nothing
	KeptAuthority authority = keptAuthority(engine_);
	return [this, steps = std::move(steps), sender = &sender, event = std::move(event), locals = std::move(locals),
	        where = std::move(where), authority = std::move(authority)] {
		if(!engine_.loop) return;
		Sender& from = *engine_.senderFor(sender);
		const AuthorityScope holder(engine_, authority);
		handle(steps, from, event, *locals, where);
	};
}

void Steps::runNamed(const std::string& name, Sender& sender, const json& event, const Scope& locals,
                     const std::string& where) {
	if(engine_.programs.advisesAction(name)) {
		engine_.programs.runAdvised(name, sender, event, locals,
		                            [&] { runNamedAction(name, sender, event, locals, where); });
		return;
	}
	runNamedAction(name, sender, event, locals, where);
}

void Steps::runNamedAction(const std::string& name, Sender& sender, const json& event, const Scope& locals,
                           const std::string& where) {
	if(isLensWrite(engine_, name)) return engine_.writeLens(sender, locals, where);
	if(runForFeature(name, sender, event, locals, where)) return;
	const json& document = engine_.versions.document();
	const bool declared = document.contains("actions") && document["actions"].contains(name);
	if(declared && isCommand(document["actions"][name]) && document["actions"][name].contains("do")) {
		const json run = document["actions"][name]["do"]; // a command runs its "do": steps, or another action's name
		runSteps(run.is_string() ? json{{"run", run}} : run, sender, event, locals, "actions." + name + ".do");
	} else if(declared && !isCommand(document["actions"][name])) {
		const json steps = document["actions"][name]; // a copy: the steps may revise the document
		checkCommand(steps, "actions." + name);
		runSteps(steps, sender, event, locals, "actions." + name);
	} else if(engine_.programs.defines(name)) {
		engine_.programs.run(name, sender, event, locals, where);
	} else if(const auto it = engine_.nativeActions.find(name); it != engine_.nativeActions.end()) {
		if(engine_.authority) engine_.programs.checkNative(name, where);
		it->second(sender);
	} else if(engine_.unhandled) {
		if(engine_.authority) engine_.programs.checkNative(name, where);
		engine_.unhandled(name, sender);
	} else {
		fail(where, "unknown action '" + name + "'");
	}
}

// From any other code, `app.<need>` names nothing
bool Steps::runForFeature(const std::string& name, Sender& sender, const json& event, const Scope& locals,
                          const std::string& where) {
	constexpr std::string_view app = "app.";
	if(!name.starts_with(app) || name.size() == app.size()) return false;
	const std::string feature = engine_.programs.featureRunning();
	if(feature.empty()) return false;
	const std::string need = name.substr(app.size());
	const json& document = engine_.versions.document();
	const auto actions = document.find("actions");
	if(actions == document.end() || !actions->contains(feature + ".adapted." + need))
		fail(where, "the app hands the feature \"" + feature + "\" no action \"" + need + "\"");
	engine_.programs.runForFeature(
	    feature, need, [&](const std::string& adapted) { runNamedAction(adapted, sender, event, locals, where); });
	return true;
}

// Returns false when a "stop" step ends the action
bool Steps::runSteps(const json& steps, Sender& sender, const json& event, const Scope& locals,
                     const std::string& where) {
	if(++actionDepth_ > maxActionDepth) {
		--actionDepth_;
		fail(where, "actions nested too deeply (more than 48 levels)");
	}

	bool keepGoing = true;
	try {
		if(steps.is_array()) {
			for(std::size_t i = 0; i < steps.size() && keepGoing; ++i)
				keepGoing = runStep(steps[i], sender, event, locals, where + "[" + std::to_string(i) + "]");
		} else {
			keepGoing = runStep(steps, sender, event, locals, where);
		}
	} catch(...) {
		--actionDepth_;
		throw;
	}

	--actionDepth_;
	return keepGoing;
}

bool Steps::runStep(const json& step, Sender& sender, const json& event, const Scope& locals,
                    const std::string& where) {
	object(step, where);
	engine_.document.spendStep(where);
	if(engine_.authority) engine_.programs.checkStep(step, where);
	if(outsideSeen_ && !*outsideSeen_) *outsideSeen_ = reachesOutside(step);
	const Running running{*this, step, sender, event, locals, where};
	std::optional<StepMarks> marks;
	if(engine_.deviceWrites.marks().active()) marks.emplace(engine_);
	if(const std::optional<bool> stopped = engine_.mirror.stop(running)) return *stopped;
	if(const std::optional<bool> keepGoing = engine_.steps->run(running)) return *keepGoing;

	fail(
	    where,
	    "unknown step (expected set, push, remove, toggle, increment, if, forEach, while, run, call, emit, "
	    "send, connect, patch, focus, scrollTo, navigate, press, form, after, debounce, animate, copy, log, stop, "
	    "note, "
	    "accept, reject, preview, endPreview, restore, revert, undo, invoke, subscribe, respond, ask, signIn, signOut, "
	    "chooseFolder or lisp)");
}

// While a proposal is previewed its document runs, timers and all: a control step then runs only from the user's own
// input, never from a timer or a handler that fires by itself (onLoad, onShow, watch), which the proposal may arrange.
// A past commit shown by the history film is sandboxed the same way: it only shows (VERSION_CONTROL.md)
void Steps::checkControl(const std::string& where) const {
	if(engine_.personRouting()) return;
	if(engine_.versions.previewing())
		fail(where, "while a proposal is previewed, control steps run only from the user's input");
	if(engine_.versions.previewedCommit())
		fail(where, "while a past version is shown, control steps run only from the user's input");
}

} // namespace affresco::format
