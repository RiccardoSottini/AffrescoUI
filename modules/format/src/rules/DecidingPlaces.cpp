/// @file
/// The scan for the state places that decide what a press does (DecidingPlaces.hpp).

#include "DecidingPlaces.hpp"

#include "Reads.hpp"
#include "ServiceRules.hpp"

#include <affresco/lisp/Document.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <iterator>
#include <set>
#include <utility>

namespace affresco::format {

namespace {

/// The steps whose arguments say what is decided, reached or run. Not those that only pass on what the person sees
/// (a file dialog's content, the clipboard, a request to the assistant), nor `evaluate`, which takes a text for the
/// person's only if they typed it (ProgramEvaluate.cpp).
constexpr auto decidingSteps = std::to_array<std::string_view>(
    {"accept", "reject", "restore", "revert", "undo", "patch", "call", "send", "connect", "respond", "signIn",
	 "signOut", "runInTerminal", "propose", "allowRun", "denyRun", "undoRun"});

/// Whether a character may be in a name.
/// @param c The character.
/// @return Whether it may.
bool inName(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '$'; }

/// Whether a value computes anything: a text with "{{" in it, at any depth.
/// @param value The value.
/// @return Whether it does.
bool computes(const json& value) { // NOLINT(misc-no-recursion): as deep as the document, which is bounded
	if(value.is_string()) return value.get_ref<const std::string&>().contains("{{");
	return value.is_structured() && std::ranges::any_of(value, computes);
}

/// Whether a key's value is steps, or the name of an action: "onDone", "do", "run", "then".
/// @param key The key.
/// @return Whether it is.
bool holdsSteps(std::string_view key) {
	return (key.size() > 2 && key.starts_with("on") && std::isupper(static_cast<unsigned char>(key[2])) != 0) ||
	       key == "do" || key == "run" || key == "then" || key == "else";
}

/// Whether a key's value names an action to run, or a command.
/// @param key The key.
/// @return Whether it does.
bool namesAction(std::string_view key) { return holdsSteps(key) || key == "command" || key == "action"; }

/// The keys that say what runs, in data a component runs an action from: a menu's items, a palette's.
constexpr auto actionKeys = std::to_array<std::string_view>({"run", "do", "command"});

/// Where a quoted text ends.
/// @param text The text around it.
/// @param at Where it starts, at its quote.
/// @return Its closing quote's place, or past the text's end.
std::size_t closingQuote(std::string_view text, std::size_t at) {
	const char quote = text[at];
	for(++at; at < text.size() && text[at] != quote; ++at)
		if(text[at] == '\\') ++at;
	return at;
}

/// Where a part of a text ends: at a closing bracket of one it is in, or at a character outside those it opens.
/// @param text The text.
/// @param at Where the part starts.
/// @param expression Whether it is an expression, where ' quotes a string; in a program it quotes a form.
/// @param ends The character that ends it, in a text of one; "" for none. A '?' of "??" or "?." doesn't.
/// @return The end.
std::size_t endOf(std::string_view text, std::size_t at, bool expression, std::string_view ends) {
	int depth = 0;
	for(; at < text.size(); ++at) {
		const char c = text[at];
		if(c == '"' || (expression && c == '\'')) {
			at = closingQuote(text, at);
		} else if(std::string_view("([{").contains(c)) {
			++depth;
		} else if(std::string_view(")]}").contains(c)) {
			if(--depth < 0) return at;
		} else if(depth == 0 && ends.contains(c)) {
			const std::string_view after = text.substr(at + 1, 1);
			if(c != '?' || (after != "?" && after != ".")) return at;
			++at; // "??" and "?." choose no name by themselves
		}
	}
	return text.size();
}

/// Adds what can become an action's name in an expression, leaving out the condition of a choice and the names the app
/// writes out: which of those runs is the app's to choose by its state.
/// @param text The expression.
/// @param texts Gets them.
void addNaming(std::string_view text, std::vector<std::string>& texts) { // NOLINT(misc-no-recursion): ever shorter
	const std::size_t start = text.find_first_not_of(' ');
	if(start == std::string_view::npos) return;
	text = text.substr(start, text.find_last_not_of(' ') - start + 1);
	if(text.front() == '(' && endOf(text, 1, true, "") + 1 == text.size())
		return addNaming(text.substr(1, text.size() - 2), texts);
	if(const std::size_t question = endOf(text, 0, true, "?"); question < text.size() && text[question] == '?') {
		const std::size_t other = endOf(text, question + 1, true, ":");
		addNaming(text.substr(question + 1, other - question - 1), texts);
		if(other < text.size()) addNaming(text.substr(other + 1), texts);
		return;
	}
	const char quote = text.front();
	if((quote == '\'' || quote == '"') && text.find(quote, 1) == text.size() - 1) return;
	texts.emplace_back(text);
}

/// Adds what the expressions in a text give an action's key: `{title: it.name, run: state.next}`.
/// @param text The text, with "{{" in it.
/// @param texts Gets them.
void addTargets(std::string_view text, std::vector<std::string>& texts) {
	for(const std::string_view key : actionKeys)
		for(std::size_t at = text.find(key); at != std::string_view::npos; at = text.find(key, at + 1)) {
			if(at == 0 || inName(text[at - 1]) || text[at - 1] == '.') continue;
			std::size_t start = at + key.size();
			if(start < text.size() && (text[start] == '\'' || text[start] == '"')) ++start;
			while(start < text.size() && text[start] == ' ') ++start;
			if(start < text.size() && text[start] == ':')
				addNaming(text.substr(start + 1, endOf(text, start + 1, true, ",") - start - 1), texts);
		}
}

/// A program's text without its string literals, which name places it writes (":into \"state.x\"").
/// @param text The text.
/// @return It.
std::string withoutStrings(std::string_view text) {
	std::string rest;
	bool string = false;
	for(std::size_t at = 0; at < text.size(); ++at) {
		if(string && text[at] == '\\') ++at;
		else if(text[at] == '"') string = !string;
		else if(!string) rest += text[at];
	}
	return rest;
}

/// Adds the calls of a function a program's text writes: "(accept id :head ...)".
/// @param text The text.
/// @param function The function.
/// @param naming What the call names; "" for any.
/// @param texts Gets them.
void addCalls(std::string_view text, std::string_view function, std::string_view naming,
              std::vector<std::string>& texts) {
	const std::string call = "(" + std::string(function);
	for(std::size_t at = text.find(call); at != std::string_view::npos; at = text.find(call, at + 1)) {
		const std::size_t after = at + call.size();
		if(after < text.size() && !std::isspace(static_cast<unsigned char>(text[after])) && text[after] != ')')
			continue;
		const std::string_view form = text.substr(at, endOf(text, at + 1, false, "") - at);
		if(form.contains(naming)) texts.push_back(withoutStrings(form));
	}
}

/// Collects the texts that decide in a document's tree.
class DecidingScan {
public:
	/// Scans the document: its sections, whose own keys may be any name ("actions": {"undo": ...}).
	/// @param document The document.
	explicit DecidingScan(const json& document) {
		for(const auto& [section, value] : document.items()) {
			if(section == "state" || section == "services" || section == "connections" || section == "program")
				continue;
			if(!value.is_object() || value.contains("type")) walk(value);
			else
				for(const json& entry : value) walk(entry);
		}
	}

	std::vector<std::string> texts; ///< Found.

private:
	/// Scans a value.
	/// @param value A node, a step, a handler or an entry of a section.
	void walk(const json& value) { // NOLINT(misc-no-recursion): as deep as the document, which is bounded
		if(value.is_object()) {
			if(std::ranges::any_of(decidingSteps, [&](std::string_view step) { return value.contains(step); }))
				argumentsOf(value);
			walkMembers(value);
		} else if(value.is_array()) {
			for(const json& item : value) walk(item);
		} else if(computes(value)) {
			addTargets(value.get_ref<const std::string&>(), texts);
		}
	}

	/// Scans what an object holds.
	/// @param object A node, a step or a component's parameters, which may have any name, a step's too.
	void walkMembers(const json& object) { // NOLINT(misc-no-recursion): see walk()
		for(const auto& [key, item] : object.items()) {
			if(item.is_string() && namesAction(key) && computes(item)) addName(item.get_ref<const std::string&>());
			if(key == "with" && item.is_object()) walkMembers(item);
			else walk(item);
		}
	}

	/// Adds what a text gives an action's name.
	/// @param text The text, with "{{" in it.
	void addName(std::string_view text) {
		if(text.starts_with("{{") && text.find("}}") == text.size() - 2)
			addNaming(text.substr(2, text.size() - 4), texts);
		else texts.emplace_back(text);
	}

	/// Adds a step's arguments, but for the steps that run after it.
	/// @param step The step.
	void argumentsOf(const json& step) {
		for(const auto& [key, item] : step.items())
			if(!holdsSteps(key) && computes(item)) texts.push_back(item.dump());
	}
};

/// Adds what the definitions of a program give the deciding steps they call.
/// @param document The document.
/// @param texts Gets it.
void addDefinitions(const json& document, std::vector<std::string>& texts) {
	if(!lisp::hasProgram(document)) return;
	for(const auto& [file, entries] : document["program"].items())
		for(const auto& [name, text] : entries.items())
			if(text.is_string())
				for(const std::string_view step : decidingSteps)
					addCalls(text.get_ref<const std::string&>(), step, {}, texts);
}

/// Adds the arguments of the uses of services and connections that write or run.
/// @param document The document.
/// @param services The host's services, or nullptr.
/// @param texts Gets them.
void addUses(const json& document, const services::Services* services, std::vector<std::string>& texts) {
	for(const std::string& use : changingUses(document, services)) {
		const std::size_t space = use.find(' ');
		const std::size_t line = use.find('\n');
		if(line == std::string::npos) continue; // no arguments
		const std::string_view arguments = std::string_view(use).substr(line + 1);
		if(arguments.starts_with('{') || arguments.starts_with('[') || arguments.starts_with('"'))
			texts.emplace_back(arguments);
		else
			addCalls(arguments, std::string_view(use).substr(0, space),
			         std::string_view(use).substr(space + 1, line - space - 1), texts);
	}
}

/// The computed values a text names.
/// @param text The text.
/// @return They.
std::vector<std::string> computedIn(std::string_view text) {
	static constexpr std::string_view prefix = "computed.";
	std::vector<std::string> names;
	for(std::size_t at = text.find(prefix); at != std::string_view::npos; at = text.find(prefix, at + 1)) {
		std::size_t end = at + prefix.size();
		while(end < text.size() && inName(text[end])) ++end;
		names.emplace_back(text.substr(at + prefix.size(), end - at - prefix.size()));
	}
	return names;
}

/// Adds the declarations of the computed values the texts read, and those these read.
/// @param document The document.
/// @param texts The texts; gets them.
void addComputed(const json& document, std::vector<std::string>& texts) {
	const auto section = document.find("computed");
	if(section == document.end() || !section->is_object()) return;
	std::set<std::string> added;
	for(std::size_t i = 0; i < texts.size(); ++i)
		for(const std::string& name : computedIn(texts[i]))
			if(const auto value = section->find(name); value != section->end() && added.insert(name).second)
				texts.push_back(value->dump());
}

/// Collects the objects in a value that name an action to run.
/// @param value The value.
/// @param names The app's actions and commands.
/// @param found Gets them.
// NOLINTNEXTLINE(misc-no-recursion): as deep as the value, which is bounded
void collectRunning(const json& value, const std::set<std::string, std::less<>>& names,
                    std::vector<const json*>& found) {
	if(!value.is_structured()) return;
	const auto runs = [&](const json& what) {
		if(what.is_string()) return names.contains(what.get_ref<const std::string&>());
		return what.is_array() && std::ranges::any_of(what, [](const json& step) { return step.is_object(); });
	};
	if(value.is_object() && std::ranges::any_of(actionKeys, [&](std::string_view key) {
		   const auto what = value.find(key);
		   return what != value.end() && runs(*what);
	   }))
		found.push_back(&value);
	for(const json& inside : value) collectRunning(inside, names, found);
}

/// The place written after "state" in a text, as ".board.cards".
/// @param text The text.
/// @param at Where "state" ends.
/// @return The place, "" for the whole state.
std::string placeAfter(std::string_view text, std::size_t at) {
	std::string place;
	while(at + 1 < text.size() && text[at] == '.' && inName(text[at + 1])) {
		const std::size_t start = ++at;
		while(at < text.size() && inName(text[at])) ++at;
		appendKey(place, text.substr(start, at - start));
	}
	return place;
}

/// Leaves out the places inside another.
/// @param places The places.
/// @return The others, sorted.
std::vector<std::string> outermost(std::vector<std::string> places) {
	std::ranges::sort(places);
	std::vector<std::string> kept;
	for(std::string& place : places)
		if(std::ranges::none_of(kept, [&](const std::string& around) { return contains(around, place); }))
			kept.push_back(std::move(place));
	return kept;
}

} // namespace

std::vector<std::string> statePlacesIn(std::string_view text) {
	static constexpr std::string_view word = "state";
	std::vector<std::string> places;
	for(std::size_t at = text.find(word); at != std::string_view::npos; at = text.find(word, at + word.size())) {
		const char before = at > 0 ? text[at - 1] : ' ';
		const std::size_t end = at + word.size();
		const char after = end < text.size() ? text[end] : ' ';
		// "mystate", "event.state", "states", ":state", "app-state", and a key: "state"
		if(inName(before) || inName(after) || std::string_view(".:-").contains(before) || after == '-' ||
		   (before == '"' && after == '"'))
			continue;
		std::string place = placeAfter(text, end);
		if(std::ranges::find(places, place) == places.end()) places.push_back(std::move(place));
	}
	return places;
}

std::set<std::string, std::less<>> runnableNames(const json& document) {
	std::set<std::string, std::less<>> names;
	for(const char* section : {"actions", "commands"})
		if(const auto entries = document.find(section); entries != document.end() && entries->is_object())
			for(const auto& [name, steps] : entries->items()) names.insert(name);
	if(lisp::hasProgram(document))
		for(const json& entries : document["program"])
			for(const auto& [name, text] : entries.items()) names.insert(name);
	return names;
}

bool bringsAction(const json* before, const json& after, const std::set<std::string, std::less<>>& names) {
	std::vector<const json*> now;
	collectRunning(after, names, now);
	if(now.empty()) return false;
	std::vector<const json*> old;
	if(before) collectRunning(*before, names, old);
	return std::ranges::any_of(now, [&](const json* object) {
		return std::ranges::none_of(old, [&](const json* known) { return *known == *object; });
	});
}

std::vector<std::string> bindingPlaces(const json& document) {
	const auto path = document.find("keyBindings");
	if(path == document.end() || !path->is_string()) return {};
	return statePlacesIn(path->get_ref<const std::string&>());
}

std::vector<std::string> decidingPlaces(const json& document, const services::Services* services) {
	std::vector<std::string> texts = DecidingScan(document).texts;
	addDefinitions(document, texts);
	addUses(document, services, texts);
	addComputed(document, texts);
	std::vector<std::string> places;
	for(const std::string& text : texts) std::ranges::move(statePlacesIn(text), std::back_inserter(places));
	return outermost(std::move(places));
}

} // namespace affresco::format
