/// @file
/// The def-forms as the language reads them (affresco/lisp/DefForms.hpp), and what defines a form another module
/// registered, from what the table says it takes.

#include <affresco/lisp/DefForms.hpp>

#include "machine/Definitions.hpp"
#include "machine/DefinitionsParts.hpp"
#include "machine/Machine.hpp"

#include <affresco/notation/Lexer.hpp>

#include <algorithm>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace affresco::lisp {

std::string_view documentName(DocumentKind kind) noexcept {
	switch(kind) {
	case DocumentKind::Screen:
		return "a screen";
	case DocumentKind::Server:
		return "a server";
	case DocumentKind::Infrastructure:
		return "an infrastructure";
	}
	return "";
}

std::string_view documentFormat(DocumentKind kind) noexcept {
	switch(kind) {
	case DocumentKind::Screen:
		return "affrescoui-screen";
	case DocumentKind::Server:
		return "affrescoui-server";
	case DocumentKind::Infrastructure:
		return "affrescoui-infrastructure";
	}
	return "";
}

int documentVersion(DocumentKind kind) noexcept { return kind == DocumentKind::Screen ? 2 : 1; }

bool onlyBuilds(std::string_view word) noexcept {
	const DefForm* form = defForm(word);
	return form && form->runs == DefRuns::Nothing && !form->prefix.empty();
}

bool definesFunction(std::string_view word) noexcept {
	const DefForm* form = defForm(word);
	return form && form->runs == DefRuns::Function;
}

bool definesCode(const Definition& definition) noexcept {
	return definition.form && (definition.form->runs == DefRuns::Function || definition.form->runs == DefRuns::View);
}

namespace {

/// Refuses a definition that isn't written as its form is, saying how it is.
/// @param form The definition.
/// @param known Its form.
/// @param name Its address.
/// @throws LispError Always.
[[noreturn]] void failTaking(const Value& form, const DefForm& known, const std::string& name) {
	const DefTakes& takes = known.takes;
	std::string text(known.name);
	text += " takes a name";
	if(takes.valueFirst) text += ", a value";
	if(takes.doc) text += ", maybe a docstring";
	if(takes.options) text += ", :key value options";
	if(takes.arguments) text += ", its arguments, a vector, and its body";
	if(takes.value) text += ", and one value";
	failDefinition(form, name, text);
}

/// A definition's options, those the running document works out made bindings (DefForm::conditions).
/// @param machine The machine.
/// @param definition The definition.
/// @param form Its form.
/// @param at Where they start; set to past them.
/// @return Them, as a map.
Value registeredOptions(Machine& machine, const Definition& definition, const Value& form, std::size_t& at) {
	const Value written = optionsOf(machine, form, at, definition.name);
	if(definition.form->conditions.empty()) return written;
	std::vector<MapEntry> entries;
	for(std::size_t option = 0; option < written.count(); ++option) {
		const std::string_view key = written.keyAt(option);
		const bool condition = std::ranges::find(definition.form->conditions, key) != definition.form->conditions.end();
		entries.push_back(
		    {key, condition ? conditionOf(machine, written.valueAt(option), form.place()) : written.valueAt(option)});
	}
	return machine.heap.map(std::move(entries), form.place());
}

/// Defines the function of a definition that takes arguments and a body, named as its address.
/// @param machine The machine.
/// @param definition The definition; gets its global.
/// @param form Its form.
/// @param at Where the arguments are.
/// @param context Who the code belongs to.
void defineFunctionOf(Machine& machine, Definition& definition, const Value& form, std::size_t at,
                      const CompileContext& context) {
	if(at >= form.count() || form.at(at).kind() != Kind::Vector) failTaking(form, *definition.form, definition.name);
	std::vector<Value> function = {machine.heap.symbol(definition.name, form.place())};
	for(std::size_t item = at; item < form.count(); ++item) function.push_back(form.at(item));
	definition.global = &machine.global(definition.name);
	const Value fn = listOf(machine, "fn", std::move(function), form.place());
	setPending(*definition.global, compileFunctionInto(machine, *definition.global, fn, context), false);
}

} // namespace

std::function<void()> registeredInto(Machine& machine, Definition& definition, const Value& form,
                                     const CompileContext& context) {
	const DefTakes& takes = definition.form->takes;
	std::size_t at = 2;
	Value value;
	if(takes.valueFirst) value = form.at(at++); // leastItems counts it
	// The docstring may be the last item, unless what is last is the value
	const bool doc = takes.doc && at < form.count() && form.at(at).kind() == Kind::String &&
	                 !(takes.value && at + 1 == form.count());
	definition.doc = doc ? std::string(form.at(at++).text()) : "";
	const Value options = takes.options ? registeredOptions(machine, definition, form, at)
	                                    : machine.heap.map(std::vector<MapEntry>(), form.place());
	if(takes.arguments) {
		defineFunctionOf(machine, definition, form, at, context);
	} else {
		if(takes.value && at < form.count()) value = form.at(at++);
		else if(takes.value) failTaking(form, *definition.form, definition.name);
		if(at != form.count()) failTaking(form, *definition.form, definition.name);
	}
	const std::vector<Value> both = {options, value};
	return compileDataInto(machine, definition,
	                       machine.heap.sequence(Kind::Vector, std::span<const Value>(both), form.place()), context);
}

} // namespace affresco::lisp
