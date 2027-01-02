/// @file
/// The control flow steps: if, forEach, while, run.

#include "Engine.hpp"
#include "BuildLimits.hpp"

namespace affresco::format {

namespace {

/// "forEach": runs "do" for each item of a list, with "as" (item) and "index".
/// @param s The step.
/// @return false if a "stop" step ended it.
bool forEach(const Running& s) {
	const json& step = s.step;
	const std::string& where = s.where;
	MarkedParts parts;
	const json items = s.list(step["forEach"], where + ".forEach", parts); // a copy: the steps may change the list
	if(!items.is_array()) fail(where + ".forEach", "expected a list");
	if(items.size() > maxLoopIterations) fail(where + ".forEach", "list too long");
	const std::string name = step.contains("as") ? string(step["as"], where + ".as") : "item";
	const std::string indexName = step.contains("index") ? string(step["index"], where + ".index") : "index";
	for(std::size_t i = 0; i < items.size(); ++i) {
		s.steps.engine().document.spendStep(where + ".forEach"); // an item is a step, even with nothing to "do"
		MarkedParts own;
		if(!parts.empty()) addParts(own, partsWithin(parts, "/" + std::to_string(i)), keyPlace(name));
		const Scope scope = s.with({{name, items[i]}, {indexName, i}}, std::move(own));
		if(!s.run(step.value("do", json::array()), scope, where + ".do")) return false;
	}
	return true;
}

/// "run": runs an action by name, with "with" as its own variables.
/// @param s The step.
void runAction(const Running& s) {
	// "with": the action's own variables, e.g. {"run": "moveCard", "with": {"to": "{{c + 1}}"}}
	json vars = json::object();
	MarkedParts parts;
	// or computed whole, e.g. {"with": "{{item.with}}"} (null: none)
	if(const auto with = s.step.find("with"); with != s.step.end() && with->is_object())
		for(const auto& [name, v] : with->items()) {
			MarkedParts own;
			vars[name] = s.value(v, s.where + ".with." + name, own);
			addParts(parts, own, keyPlace(name));
		}
	else if(with != s.step.end())
		if(const json computed = s.value(*with, s.where + ".with", parts); !computed.is_null())
			vars.update(object(computed, s.where + ".with"));
	const Scope scope = s.with(std::move(vars), std::move(parts));
	s.steps.runNamed(text(s.deciding("run")), s.sender, s.event, scope, s.where + ".run");
}

/// Runs a control flow step.
/// @param s The step.
/// @return std::nullopt if it isn't one, else whether to keep going.
std::optional<bool> runFlowStep(const Running& s) {
	const json& step = s.step;
	const std::string& where = s.where;

	if(step.contains("if")) {
		const char* branch = format::truthy(s.value("if")) ? "then" : "else";
		return step.contains(branch) ? s.run(step[branch], s.locals, where + "." + branch) : true;
	}
	if(step.contains("forEach")) return forEach(s);
	if(step.contains("while")) {
		std::size_t iterations = 0;
		while(format::truthy(s.value("while"))) {
			if(++iterations > maxLoopIterations) fail(where, "\"while\" ran more than 10000 times");
			s.steps.engine().document.spendStep(where);
			if(!s.run(step.value("do", json::array()), s.locals, where + ".do")) return false;
		}
		return true;
	}
	if(step.contains("run")) {
		runAction(s);
		return true;
	}
	return std::nullopt;
}

} // namespace

void registerFlowSteps(StepRegistry& registry) {
	registry.add({.name = "flow",
	              .steps = {{.name = "if",
	                         .keys = {"then", "else"},
	                         .about = "Runs one list of steps or another, by a condition.",
	                         .kind = StepKind::Free,
	                         .stays = true},
	                        {.name = "forEach",
	                         .keys = {"as", "index", "do"},
	                         .about = "Runs steps once for each item of a list.",
	                         .kind = StepKind::Free,
	                         .stays = true},
	                        {.name = "while",
	                         .keys = {"do"},
	                         .about = "Runs steps again and again while a condition holds.",
	                         .kind = StepKind::Free,
	                         .stays = true},
	                        {.name = "run",
	                         .keys = {"with"},
	                         .about = "Runs an action by its name.",
	                         .kind = StepKind::Free,
	                         .stays = true}},
	              .run = runFlowStep});
}

} // namespace affresco::format
