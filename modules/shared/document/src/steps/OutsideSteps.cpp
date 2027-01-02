/// @file
/// The steps that reach the application, peers and the document: call, cancel, emit, send, connect, patch.

#include "Engine.hpp"

#include <algorithm>
#include <array>

namespace affresco::format {

namespace {

/// "call": a native function (its result "into" a state path; "onError" if it throws) or a native action; one
/// nobody registered is an error, or nothing at all with placeholder calls.
/// @param s The step.
/// @return Whether to keep going.
bool call(const Running& s) {
	const json& step = s.step;
	const std::string& where = s.where;
	Engine& engine = s.steps.engine();
	const std::string name = string(step["call"], where + ".call");
	if(const auto slow = engine.asyncCalls.find(name); slow != engine.asyncCalls.end())
		return engine.calls.start(s, name, slow->second);
	if(const auto native = engine.nativeCalls.find(name); native != engine.nativeCalls.end()) {
		const json arguments = step.contains("with") ? s.deciding("with") : json::object();
		json result;
		try {
			result = native->second(arguments);
			if(step.contains("into")) s.store("into", result, {});
		} catch(const DocumentError&) {
			throw;
		} catch(const std::exception& error) {
			if(!step.contains("onError")) fail(where + ".call", name + ": " + error.what());
			const Scope scope = s.with({{"error", error.what()}});
			return s.run(step["onError"], scope, where + ".onError");
		}
		if(step.contains("then")) {
			const Scope scope = s.with({{"result", std::move(result)}});
			return s.run(step["then"], scope, where + ".then");
		}
	} else if(const auto it = engine.nativeActions.find(name); it != engine.nativeActions.end()) {
		it->second(s.sender);
	} else if(!engine.placeholderCalls) {
		const std::string error = "no native action '" + name + "' registered";
		// A host without it is an error the step handles, as one the function throws (a screen that runs elsewhere)
		if(!step.contains("onError")) fail(where + ".call", error);
		const Scope scope = s.with({{"error", error}});
		return s.run(step["onError"], scope, where + ".onError");
	}
	return true;
}

/// "patch": a revision of the document by the app itself, committed after the event.
/// @param s The step.
void patch(const Running& s) {
	Engine& engine = s.steps.engine();
	json revision = {{"author", "app"},
	                 {"message", s.step.contains("message") ? s.value("message") : json("")},
	                 {"patch", s.deciding("patch")}};
	if(!engine.loop) return;
	engine.scheduler.defer([&engine, revision = std::move(revision)] {
		if(const auto error = engine.versions.commit(revision)) engine.report(*error);
	});
}

/// Runs a step that reaches outside the screen.
/// @param s The step.
/// @return std::nullopt if it isn't one, else whether to keep going.
std::optional<bool> runOutsideStep(const Running& s) {
	const json& step = s.step;
	const std::string& where = s.where;
	if(std::ranges::any_of(std::array{"call", "send", "connect", "patch"},
	                       [&step](const char* key) { return step.contains(key); }))
		s.steps.checkControl(where);
	DocumentRuntime& owner = s.steps.engine().owner;

	if(step.contains("call")) return call(s);
	if(step.contains("cancel")) {
		const std::string name = string(step["cancel"], where + ".cancel");
		s.steps.engine().calls.cancel(name);
		(void)s.steps.engine().serviceCalls.cancel(name); // a service call's "id"
		return true;
	}
	if(step.contains("emit")) {
		const json message = {{"type", "event"},
		                      {"name", string(step["emit"], where + ".emit")},
		                      {"data", s.value(step.value("data", json()), where + ".data")},
		                      {"revision", s.steps.engine().versions.head().number}};
		owner.onEvent(message);
	} else if(step.contains("send")) {
		owner.onSend(string(step["send"], where + ".send"),
		             s.value(step.value("data", json::object()), where + ".data"));
	} else if(step.contains("connect")) {
		owner.onConnect(string(step["connect"], where + ".connect"));
	} else if(step.contains("patch")) {
		patch(s); // applied after the event, like any other document change
	} else {
		return std::nullopt;
	}
	return true;
}

} // namespace

void registerOutsideSteps(StepRegistry& registry) {
	registry.add(
	    {.name = "outside",
		 .steps =
		     {{.name = "call",
		       .keys = {"with", "into", "onError", "then", "loading", "progress", "timeout"},
		       .about = "Runs a function the application registered.",
		       .control = true},
		      {.name = "cancel",
		       .about = "Stops the slow calls, service calls or streams of a name or an id.",
		       .kind = StepKind::Free,
		       .stays = true},
		      {.name = "emit",
		       .keys = {"data"},
		       .about = "Tells every connected peer of an event.",
		       .kind = StepKind::Free},
		      {.name = "send",
		       .keys = {"data"},
		       .about = "Sends a message on a declared channel.",
		       .control = true,
		       .homeOnly = true},
		      {.name = "connect", .about = "Connects a declared channel now.", .control = true, .homeOnly = true},
		      {.name = "patch", .keys = {"message"}, .about = "Has the app revise its own document.", .control = true}},
		 .run = runOutsideStep});
}

} // namespace affresco::format
