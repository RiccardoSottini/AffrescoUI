/// @file
/// @brief Describing what a running program defines (describe-function, describe-variable, describe-key, apropos,
/// program-file and describe-form): what a limited reader's view doesn't show isn't there, and a form is described
/// only to the person's own code.

#include "Programs.hpp"
#include "ProgramForms.hpp"

#include "Engine.hpp"

#include <affresco/lisp/Document.hpp>

#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format {

json Programs::describeForm(lisp::Interpreter& interpreter, std::string_view text) {
	// Whoever's code asks, if it isn't the person's, learns nothing of what a text would do as theirs
	std::vector<std::string> authors = interpreter.authorsThatRan();
	if(engine_.authority)
		authors.insert(authors.end(), engine_.authority->authors.begin(), engine_.authority->authors.end());
	if(!std::ranges::all_of(authors, [](const std::string& author) { return isPersonsAuthor(author); })) return nullptr;
	if(text.size() > maxEvaluatedBytes) return nullptr;
	const std::size_t start = text.find_first_not_of(" \t\r\n,");
	if(start == std::string_view::npos || text[start] != '(') return nullptr;
	const std::vector<std::string> callable = interpreter.callableNames();
	const json section = engine_.versions.sourceDocument().value("program", json::object());
	json definitions = json::array();
	std::size_t expressions = 0;
	try {
		for(const lisp::FormAt& form : lisp::formsOf(text, std::string(evaluatedName))) {
			const std::string head = headOf(form.text);
			if(form.kind.empty() && !interpreter.expandsToDefinition(form.text)) {
				if(std::ranges::find(callable, head) == callable.end()) return nullptr;
				++expressions;
				continue;
			}
			const std::string address = form.kind.empty() ? addressOf(form.text) : form.name;
			std::string holder = fileHolding(section, address);
			const bool replaces = !holder.empty();
			definitions.push_back({{"name", address},
			                       {"kind", form.kind.empty() ? head : form.kind},
			                       {"file", std::move(holder)},
			                       {"replaces", replaces}});
		}
	} catch(const DocumentError&) { // LispError too: a text that doesn't read whole isn't forms
		return nullptr;
	}
	return {
	    {"definitions", std::move(definitions)}, {"expressions", expressions}, {"typed", !untyped(std::string(text))}};
}

/* Describing */

std::vector<json> Programs::limitedViews(const lisp::Interpreter& interpreter) const {
	std::vector<json> views;
	std::vector<std::string> ran = interpreter.authorsThatRan();
	if(engine_.authority) ran.insert(ran.end(), engine_.authority->authors.begin(), engine_.authority->authors.end());
	for(const std::string& author : ran)
		if(std::optional<json> view = engine_.versions.readable(author)) views.push_back(std::move(*view));
	return views;
}

namespace {

/// @brief Tells whether a limited reader's view shows a name: a definition, or an action or a key by what it holds.
/// @param view The view.
/// @param section The section: "program", "actions" or "keys".
/// @param name The name.
/// @return true if it does.
bool viewShows(const json& view, const char* section, const std::string& name) {
	const auto found = view.find(section);
	if(found == view.end() || !found->is_object()) return false;
	if(std::string_view(section) != "program") return found->contains(name);
	return !fileHolding(*found, name).empty();
}

/// @brief Adds what a command says of itself to what is known of it.
/// @param action The action.
/// @param out What is known.
void addCommandFields(const json& action, json& out) {
	if(!action.is_object()) return;
	for(const char* key : {"title", "category"})
		if(action.contains(key)) out[key] = action[key];
	if(out.value("doc", "").empty() && action.contains("description")) out["doc"] = action["description"];
}

} // namespace

json Programs::describeName(lisp::Interpreter& interpreter, const std::string& name,
                            const std::vector<json>& views) const {
	const json& document = engine_.versions.document();
	const auto actions = document.find("actions");
	const bool isAction = actions != document.end() && actions->is_object() && actions->contains(name);
	const std::optional<lisp::DefinitionInfo> info = interpreter.describe(name);
	for(const json& view : views) // a limited reader: what its view doesn't show isn't there
		if(!viewShows(view, info ? "program" : "actions", name)) return nullptr;
	json out = json::object();
	if(info) {
		out = {{"name", info->name}, {"kind", info->kind}, {"doc", info->doc}, {"author", info->author}};
		if(info->place.file) out["file"] = *info->place.file;
		out["line"] = info->place.line;
		if(const std::optional<lisp::Value> global = interpreter.global(name))
			out["arguments"] = lisp::Interpreter::parametersOf(*global);
	} else if(isAction) {
		out = {{"name", name}, {"kind", "action"}};
	} else {
		return nullptr;
	}
	if(isAction) addCommandFields((*actions)[name], out);
	return out;
}

lisp::Value Programs::describePrimitive(std::string_view what, lisp::Interpreter& interpreter,
                                        std::span<const lisp::Value> arguments) {
	if(arguments.size() != 1) throw lisp::Refusal("\"" + std::string(what) + "\" takes one name");
	const json named = interpreter.toTree(arguments[0]);
	if(what == "describe-form") // anything but a text is no form, not a mistake to stop on
		return viewOf(interpreter, named.is_string() ? describeForm(interpreter, named.get<std::string>()) : json());
	if(!named.is_string()) throw lisp::Refusal("\"" + std::string(what) + "\" takes a name");
	const std::string word = named.get<std::string>();
	const std::vector<json> views = limitedViews(interpreter);
	if(what == "apropos") return viewOf(interpreter, aproposOf(interpreter, word, views));
	if(what == "program-file") return viewOf(interpreter, programFileOf(word, views));
	if(what != "describe-key") return viewOf(interpreter, describeName(interpreter, word, views));
	const json& document = engine_.versions.document();
	const auto keys = document.find("keys");
	if(keys == document.end() || !keys->is_object() || !keys->contains(word)) return {};
	for(const json& view : views)
		if(!viewShows(view, "keys", word)) return {};
	const json& bound = (*keys)[word];
	const json runs = bound.is_object() ? bound.value("run", json()) : bound;
	json out = {{"key", word}, {"runs", runs}};
	if(runs.is_string()) out["command"] = describeName(interpreter, runs.get<std::string>(), views);
	return viewOf(interpreter, std::move(out));
}

json Programs::aproposOf(lisp::Interpreter& interpreter, const std::string& text,
                         const std::vector<json>& views) const {
	std::vector<std::string> names = interpreter.definitionNames();
	const json& document = engine_.versions.document();
	if(const auto actions = document.find("actions"); actions != document.end() && actions->is_object())
		for(const auto& [name, action] : actions->items()) names.push_back(name);
	std::ranges::sort(names);
	const auto [last, end] = std::ranges::unique(names);
	names.erase(last, end);
	json found = json::array();
	for(const std::string& name : names) {
		if(!name.contains(text)) continue;
		if(json described = describeName(interpreter, name, views); !described.is_null())
			found.push_back(std::move(described));
	}
	return found;
}

json Programs::programFileOf(const std::string& file, const std::vector<json>& views) const {
	const json& source = engine_.versions.sourceDocument();
	const auto section = source.find("program");
	if(section == source.end() || !section->is_object() || !section->contains(file)) return "";
	std::string text;
	for(const auto& [name, entry] : (*section)[file].items()) {
		if(!std::ranges::all_of(views, [&](const json& view) { return viewShows(view, "program", name); })) continue;
		text += entry.get<std::string>() + "\n\n";
	}
	return text;
}

void Programs::defineLoopPrimitives(lisp::Interpreter& interpreter) {
	for(const char* word :
	    {"describe-function", "describe-variable", "describe-key", "apropos", "program-file", "describe-form"})
		interpreter.definePrimitive(word, {.capability = "read",
		                                   .pure = false,
		                                   .call = [this, what = std::string(word)](
		                                               lisp::Interpreter& in, std::span<const lisp::Value> arguments) {
			                                   return describePrimitive(what, in, arguments);
		                                   }});
	interpreter.definePrimitive(
	    "run-hooks", {.capability = "step",
		              .pure = false,
		              .call = [this](lisp::Interpreter& in, std::span<const lisp::Value> arguments) {
		                  if(arguments.empty() || arguments[0].kind() != lisp::Kind::String)
			                  throw lisp::Refusal("\"run-hooks\" takes a hook, then what its functions are given");
		                  runHookPoint(in, std::string(arguments[0].text()), arguments.subspan(1));
		                  return lisp::Value();
	                  }});
}

} // namespace affresco::format
