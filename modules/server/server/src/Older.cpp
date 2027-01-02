/// @file
/// A model as a caller knew it before its migrations (Older.hpp).

#include "Older.hpp"

#include "affresco/server/Environment.hpp"

#include <affresco/lisp/Interpreter.hpp>

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <ranges>
#include <utility>

namespace affresco::server {

/// A step of a migration.
using Step = data::MigrationStep;

Older::Older(const data::Model& model, int version) {
	const std::vector<data::Migration> chain = data::migrationsOf(model, "models." + model.name);
	for(const data::Migration& migration : std::views::reverse(chain)) {
		if(migration.from < version) break;
		for(const Step& step : std::views::reverse(migration.steps)) {
			if(step.kind == Step::Kind::Fill) continue;
			data::Migration one;
			one.steps = {step};
			const std::optional<std::vector<Step>> undone = data::inverseOf(one);
			if(undone && undone->front().kind != Step::Kind::Restore) {
				back_.push_back(undone->front());
				continue;
			}
			for(const std::string& field : step.fields) { // its old value is gone
				Step gone;
				gone.kind = Step::Kind::Drop;
				gone.fields = {field};
				back_.push_back(std::move(gone));
			}
		}
	}
}

std::optional<std::set<std::string>> Older::needs(const std::string& name) const {
	std::set<std::string> names{name};
	for(const Step& step : std::views::reverse(back_)) {
		if(step.kind == Step::Kind::Drop) {
			if(names.contains(step.fields.front())) return std::nullopt;
			continue;
		}
		if(std::ranges::none_of(step.into, [&](const std::string& into) { return names.contains(into); })) continue;
		for(const std::string& into : step.into) names.erase(into);
		names.insert(step.fields.begin(), step.fields.end());
	}
	return names;
}

json Older::of(json record, const data::Evaluator& evaluate) const {
	for(const Step& step : back_) {
		const bool whole =
		    std::ranges::all_of(step.fields, [&](const std::string& field) { return record.contains(field); });
		try {
			if(whole) data::applyStep(step, record, evaluate);
		} catch(const data::DataError&) { // its code can't run on this value: the caller is given none
			for(const std::string& into : step.into) record.erase(into);
		}
	}
	return record;
}

data::Evaluator migrationCode() {
	/// The code made ready, and where it runs.
	struct Running {
		/// Bounds the first. @return The bounds.
		static lisp::Limits limits() {
			lisp::Limits made;
			made.budget = each();
			return made;
		}
		/// Bounds each run. @return The bounds.
		static lisp::Budget each() { return {.operations = 100'000, .bytes = std::size_t{8} << 20U}; }
		lisp::Interpreter interpreter{limits()};      ///< Where.
		std::map<std::string, lisp::Value> functions; ///< By their text.
	};
	return
	    [running = std::shared_ptr<Running>()](const std::string& expression, const json& variables) mutable -> json {
		    if(!running) { // most programs have no migration that works anything out
			    running = std::make_shared<Running>();
			    running->interpreter.setPure(true);
		    }
		    const std::string text = expression.starts_with("{{") && expression.ends_with("}}")
			                             ? expression.substr(2, expression.size() - 4)
			                             : expression;
		    lisp::Interpreter& interpreter = running->interpreter;
		    interpreter.setBudget(Running::each());
		    try {
			    auto found = running->functions.find(text);
			    if(found == running->functions.end()) {
				    const std::string function = "migration" + std::to_string(running->functions.size());
				    (void)interpreter.eval("(defn " + function + " [value record] " + text + ")", "a migration");
				    found = running->functions.emplace(text, *interpreter.global(function)).first;
			    }
			    const lisp::Interpreter::Transient region(interpreter);
			    const auto shown = [&](const char* name) {
				    json value = variables.value(name, json());
				    return value.is_null() ? lisp::Value()
					                       : interpreter.viewJson(std::make_shared<const json>(std::move(value)));
			    };
			    const std::array<lisp::Value, 2> given = {shown("value"), shown("record")};
			    return interpreter.toTree(interpreter.call(found->second, given));
		    } catch(const lisp::LispError& error) {
			    throw data::DataError("migration", error.message());
		    }
	    };
}

} // namespace affresco::server
