/// @file
/// What the data definition forms build (Machine.hpp): commands, custom values, screens, sections' members,
/// components, keys, parts, defaults and the extensions the host runs.

#include "compiler/Compiler.hpp"
#include "machine/Definitions.hpp"
#include "machine/DefinitionsParts.hpp"
#include "machine/Machine.hpp"

#include <cstddef>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace affresco::lisp {

std::function<void()> compileDataInto(Machine& machine, Definition& definition, const Value& data,
                                      CompileContext context, bool code) {
	return [&machine, &definition, data, context = std::move(context), code] {
		const std::uint64_t saved = std::exchange(machine.gensymCounter(), 0);
		Compiler compiler(machine, context);
		definition.data = code ? compiler.thunk(data) : compiler.templateThunk(data);
		machine.gensymCounter() = saved;
	};
}

Value conditionOf(Machine& machine, const Value& value, Place place) {
	const bool binding = value.kind() == Kind::String || (value.kind() == Kind::List && headWord(value) == "unquote");
	if(value.kind() == Kind::Boolean) // a condition is a text: the binding of the value
		return machine.heap.string(value.asBoolean() ? "{{true}}" : "{{false}}", value.place());
	return binding ? value : listOf(machine, "unquote", {value}, place); // worked out by the running app
}

namespace {

/// Refuses an extension that doesn't say what it joins: `(add-hook hook function)`, `(advice target :how
/// function)`.
/// @param form The form.
/// @param definition What it defines, its words read.
void checkExtension(const Value& form, const Definition& definition) {
	const std::vector<std::string>& words = definition.targets;
	if(definition.kind != "advice") {
		if(words.size() != 2) failDefinition(form, definition.name, definition.kind + " takes a hook and a function");
		return;
	}
	if(words.size() != 3 || (words[1] != "before" && words[1] != "after" && words[1] != "around"))
		failDefinition(form, definition.name, "advice takes a target, :before, :after or :around, and a function");
}

/// The data of a `defpart` or a `defdefaults`: its `:section value` pairs.
/// @param machine The machine.
/// @param definition The definition.
/// @param form Its form.
/// @return The pairs, as a map.
Value optionsData(Machine& machine, const Definition& definition, const Value& form) {
	std::size_t at = pastDoc(form, 2);
	Value data = optionsOf(machine, form, at, definition.name);
	if(at != form.count() || data.count() == 0)
		failDefinition(form, definition.name,
		               definition.kind + " takes a name, maybe a docstring, and :section value pairs");
	return data;
}

/// The data of a `defkey`: what it runs.
/// @param definition The definition.
/// @param form Its form.
/// @return What it runs.
Value keyData(const Definition& definition, const Value& form) {
	const std::size_t at = pastDoc(form, 2);
	if(at + 1 != form.count())
		failDefinition(form, definition.name, "defkey takes a key, maybe a docstring, and what it runs");
	return form.at(at);
}

/// Records an `add-hook`, a `remove-hook` or an `advice`, which the host runs: its targets and its docstring.
/// @param definition The definition.
/// @param form Its form.
void recordExtension(Definition& definition, const Value& form) {
	for(std::size_t item = 1; item < form.count(); ++item)
		if(item < 2 || docAt(form, item).empty()) definition.targets.emplace_back(form.at(item).text());
	definition.doc = docAt(form, 2);
	checkExtension(form, definition);
}

} // namespace

Value Machine::commandData(Definition& definition, const Value& form, const CompileContext& context) {
	std::size_t at = pastDoc(form, 2);
	const Value data = optionsOf(*this, form, at, definition.name);
	if(at >= form.count() || form.at(at).kind() != Kind::Vector)
		failDefinition(form, definition.name, "defcommand takes its parameters, a vector, before its body");
	std::vector<Value> function = {form.at(1)};
	for(std::size_t item = at; item < form.count(); ++item) function.push_back(form.at(item));
	definition.global = &global(definition.name);
	const Value fn = listOf(*this, "fn", std::move(function), form.place());
	setPending(*definition.global, compileFunctionInto(*this, *definition.global, fn, context), false);
	return data;
}

Value Machine::customData(Definition& definition, const Value& form, const CompileContext& context) {
	definition.doc = docAt(form, 3);
	std::size_t at = pastDoc(form, 3);
	const Value data = optionsOf(*this, form, at, definition.name);
	if(at != form.count())
		failDefinition(form, definition.name, "defcustom takes a name, a value, maybe a docstring, and options");
	definition.global = &global(definition.name);
	setPending(*definition.global, compileValueInto(*this, *definition.global, form.at(2), context), false);
	return data;
}

Value Machine::screenData(const Definition& definition, const Value& form) {
	std::size_t at = pastDoc(form, 2);
	const Value options = optionsOf(*this, form, at, definition.name);
	if(at + 1 != form.count())
		failDefinition(form, definition.name, "defscreen holds one root node, after its options");
	const std::vector<Value> both = {options, form.at(at)};
	return heap.sequence(Kind::Vector, std::span<const Value>(both), form.place());
}

Value Machine::formData(Definition& definition, const Value& form) {
	definition.doc = docAt(form, 2);
	std::size_t at = pastDoc(form, 2);
	const Value options = optionsOf(*this, form, at, definition.name);
	if(at + 1 != form.count())
		failDefinition(form, definition.name, "defform holds one root node, after a docstring and :when");
	std::vector<MapEntry> entries;
	for(std::size_t key = 0; key < options.count(); ++key) {
		if(options.keyAt(key) != "when") failDefinition(form, definition.name, "defform's only option is :when");
		entries.push_back({"when", conditionOf(*this, options.valueAt(key), form.place())});
	}
	entries.push_back({"node", form.at(at)});
	if(!definition.doc.empty()) entries.push_back({"note", heap.string(definition.doc)});
	return heap.map(std::move(entries), form.place());
}

Value Machine::sectionData(Definition& definition, const Value& form) {
	const bool state = definition.kind == "defstate";
	std::size_t at = pastDoc(form, 2);
	if(state) { // (defstate name value "doc"? :type schema): the docstring may be the last item
		at = 3;
		if(at < form.count() && form.at(at).kind() == Kind::String) definition.doc = std::string(form.at(at++).text());
		const Value options = optionsOf(*this, form, at, definition.name);
		if(at != form.count())
			failDefinition(form, definition.name, "defstate takes a name, a value, maybe a docstring, and :type");
		for(std::size_t key = 0; key < options.count(); ++key)
			if(options.keyAt(key) != "type") failDefinition(form, definition.name, "defstate's only option is :type");
		const std::vector<Value> both = {form.at(2), options};
		return heap.sequence(Kind::Vector, std::span<const Value>(both), form.place());
	}
	if(at + 1 != form.count())
		failDefinition(form, definition.name, definition.kind + " takes a name, maybe a docstring, and one value");
	if(definition.kind == "defcomputed") // worked out as a `~form` is: a binding when it needs the running app
		return listOf(*this, "unquote", {form.at(at)}, form.place());
	return form.at(at);
}

namespace {

/// Whether a component's defaults hold a `~form`, which the running app works out (`:width ~window.width`).
/// @param form The map of defaults, or a value in it; its depth is the reader's to bound.
/// @return true if one does.
bool holdsUnquote(const Value& form) {
	if(form.kind() == Kind::List && headWord(form) == "unquote") return true;
	if(form.kind() == Kind::Map) {
		for(std::size_t key = 0; key < form.count(); ++key)
			if(holdsUnquote(form.valueAt(key))) return true;
	} else if(form.isSequence()) {
		for(std::size_t item = 0; item < form.count(); ++item)
			if(holdsUnquote(form.at(item))) return true;
	}
	return false;
}

} // namespace

Value Machine::componentData(Definition& definition, const Value& form) {
	const std::size_t at = pastDoc(form, 2);
	if(at + 1 >= form.count() || form.at(at).kind() != Kind::Map)
		failDefinition(form, definition.name,
		               "defcomponent takes a name, maybe a docstring, its parameters as a map of their defaults, and "
		               "a body that gives its node");
	const Value params = form.at(at);
	std::vector<Value> bindings; // each parameter is a name of the running app: `on` is "{{on}}"
	for(std::size_t key = 0; key < params.count(); ++key) {
		const Value name = heap.symbol(params.keyAt(key), form.place());
		if(name.text().empty() || name.text().contains('.') || Compiler::isSpecial(name.text()))
			failDefinition(form, definition.name, "a component's parameter is a plain name");
		bindings.push_back(name);
		bindings.push_back(listOf(*this, "quote", {name}, form.place()));
	}
	// :runsActions, the parameter whose items' `run` it runs (or true), before the body
	Value runsActions;
	std::size_t first = at + 1;
	while(first + 1 < form.count() && form.at(first).kind() == Kind::Keyword) {
		if(form.at(first).text() != "runsActions")
			failDefinition(form, definition.name, "defcomponent's only option is :runsActions");
		runsActions = form.at(first + 1);
		first += 2;
	}
	if(first >= form.count()) failDefinition(form, definition.name, "defcomponent needs a body that gives its node");
	// The defaults are data; where one is a `~form` they are a template, whose plain words are the same data
	const std::string_view defaults = holdsUnquote(params) ? "backquote" : "quote";
	std::vector<Value> body = {heap.string(definition.doc), listOf(*this, defaults, {params}, form.place()),
	                           listOf(*this, "quote", {runsActions}, form.place())};
	std::vector<Value> forms;
	for(std::size_t item = first; item < form.count(); ++item) forms.push_back(form.at(item));
	body.push_back(listOf(*this, "do", std::move(forms), form.place()));
	const Value made = listOf(*this, "%component", std::move(body), form.place());
	return listOf(*this, "let", {heap.sequence(Kind::Vector, std::move(bindings), form.place()), made}, form.place());
}

void Machine::defineVocabulary(Definition& definition, const Value& form, const CompileContext& context) {
	const std::string& kind = definition.kind;
	Value data;
	if(kind == "defcommand") {
		data = commandData(definition, form, context);
	} else if(kind == "defcustom") {
		data = customData(definition, form, context);
	} else if(kind == "defscreen") {
		data = screenData(definition, form);
	} else if(kind == "defform") {
		data = formData(definition, form);
	} else if(kind == "defcomponent") {
		CompileContext code = context;
		code.view = true;
		definition.pending = compileDataInto(*this, definition, componentData(definition, form), std::move(code), true);
		return;
	} else if(!definition.form->section.empty() && !definition.form->prefix.empty()) {
		data = sectionData(definition, form);
	} else if(kind == "defpart" || kind == "defdefaults") {
		data = optionsData(*this, definition, form);
	} else if(kind == "defkey") {
		data = keyData(definition, form);
	} else { // add-hook, remove-hook, advice: recorded, and the host runs them
		recordExtension(definition, form);
		return;
	}
	definition.pending = compileDataInto(*this, definition, data, context);
}

} // namespace affresco::lisp
