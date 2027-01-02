/// @file
/// What `check` finds in a program's code: names nothing defines, and what a function reads and writes
/// (ProgramParts.hpp).

#include "HostWords.hpp"
#include "ProgramParts.hpp"

#include "affresco/server/Reading.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <span>
#include <utility>

namespace affresco::server {

namespace {

/// The definition a generated function is of. @param name `menu%1`. @return `menu`.
std::string ownerOf(const std::string& name) { return name.substr(0, name.find('%')); }

/// Everything a definition's code reaches by name, itself among it. @param used What each uses. @param from The name.
/// @return The names.
std::set<std::string> reached(const std::map<std::string, std::vector<std::string>>& used, const std::string& from) {
	std::set<std::string> seen = {from};
	std::vector<std::string> left = {from};
	while(!left.empty()) {
		const auto uses = used.find(left.back());
		left.pop_back();
		if(uses == used.end()) continue;
		for(const std::string& name : uses->second)
			if(seen.insert(name).second) left.push_back(name);
	}
	return seen;
}

/// The texts a definition calls a word with. @param calls The program's calls. @param definition It. @param word The
/// word.
/// @return They.
std::vector<std::string> textsOf(const lisp::NamedCalls& calls, const std::string& definition,
                                 const std::string& word) {
	const auto found = calls.find(definition);
	if(found == calls.end()) return {};
	const auto texts = found->second.texts.find(word);
	return texts == found->second.texts.end() ? std::vector<std::string>{} : texts->second;
}

/// Collects the viewer's names a condition reads: a rule's small form is never compiled. @param condition It.
/// @param names Gets them.
void viewerNamesOf(const Condition& condition, std::set<std::string>& names) {
	for(const Condition& part : condition.parts) viewerNamesOf(part, names);
	for(const Operand* side : {&condition.left, &condition.right})
		if(side->from == Operand::From::Viewer) names.insert(side->path.empty() ? "id" : side->path.front());
}

} // namespace

void Builder::checkCode() {
	if(!buildCode()) return;
	const lisp::NamedCalls& calls = out_.code.namedCalls();
	for(const auto& [definition, call] : calls) {
		for(const std::string& path : textsOf(calls, definition, "%read")) checkRead(definition, path);
		for(const char* word : {"insert", "update-record", "delete", "record"})
			for(const std::string& model : textsOf(calls, definition, word)) checkRecords(definition, word, model);
		for(const std::string& operation : textsOf(calls, definition, "request")) checkRequest(definition, operation);
	}
	for(const Rule& rule : out_.rules)
		if(rule.holds) viewerNamesOf(*rule.holds, out_.viewerNames);
	for(const auto& [name, command] : out_.commands)
		for(const std::string& used : reached(out_.code.namesUsed(), command.function))
			if(std::ranges::contains(textsOf(calls, used, "%read"), std::string("viewer.roles")))
				find(command, "it decides by viewer.roles: who may is a rule's to say, where a review can read it",
				     false);
}

std::string Builder::placed(const std::string& file) const {
	return file.starts_with(prefix_) ? file.substr(prefix_.size()) : file;
}

bool Builder::buildCode() {
	lisp::Program& code = out_.code;
	for(const auto& [file, text] : out_.namespaces) code.declareNamespace(prefix_ + file, text);
	try {
		code.addFile(hostMacros, "server words");
	} catch(const lisp::LispError& error) { // the program has a definition of that name
		say(error.definition(), "\"" + error.definition() + "\" is a word of the server's own: name it otherwise",
		    true);
		return false;
	}
	for(const std::string_view word : hostWords)
		code.definePure(std::string(word),
		                {.capability = "",
		                 .pure = true,
		                 .reserved = false,
		                 .call = [](lisp::Interpreter&, std::span<const lisp::Value>) { return lisp::Value(); }});
	try {
		(void)code.build({.budget = {.operations = 20000000, .bytes = std::size_t{256} << 20U}});
	} catch(const lisp::LispError& error) {
		findings_.push_back(
		    {true, error.message(), placed(error.file()), error.line(), error.column(), ownerOf(error.definition())});
		return false;
	}
	for(const lisp::UndefinedName& name : code.undefinedNames())
		if(!std::ranges::contains(hostVariables, std::string_view(name.name)) &&
		   !std::ranges::contains(hostWords, std::string_view(name.name)))
			findings_.push_back({true, "nothing is called \"" + name.name + "\"", placed(name.file), name.line,
			                     name.column, ownerOf(name.definition)});
	return true;
}

void Builder::say(const std::string& function, const std::string& message, bool error) {
	Finding finding{error, message, "", 0, 0, ownerOf(function)};
	const auto entry = std::ranges::find(out_.code.entries(), function, &lisp::Entry::name);
	if(entry != out_.code.entries().end()) {
		finding.file = placed(entry->file);
		finding.line = entry->line;
		finding.column = entry->column;
	}
	findings_.push_back(std::move(finding));
}

void Builder::checkRead(const std::string& function, const std::string& path) {
	const std::string root = path.substr(0, path.find('.'));
	std::string name = path.size() > root.size() ? path.substr(root.size() + 1) : "";
	name.erase(std::min(name.find('.'), name.size()));
	if(root == "viewer") out_.viewerNames.insert(name.empty() ? "*" : name);
	if(root == "data" && !out_.queries.contains(name) && !around_.queries.contains(name))
		say(function, "data." + name + ": there is no query \"" + name + "\"", true);
}

void Builder::checkRequest(const std::string& function, const std::string& operation) {
	const std::size_t dot = std::min(operation.find('.'), operation.size());
	const Definition* connection = named(operation.substr(0, dot));
	if(!connection || connection->kind != "defconnection" || dot == operation.size() ||
	   !connection->options["operations"].contains(operation.substr(dot + 1)))
		say(function, "(request \"" + operation + "\"): no connection has such an operation", true);
}

std::vector<std::string> Program::steps(const Definition& workflow) const {
	std::vector<std::string> steps;
	for(const std::string& used : reached(impl_->code.namesUsed(), workflow.function))
		for(std::string& step : textsOf(impl_->code.namedCalls(), used, "%step")) steps.push_back(std::move(step));
	return steps;
}

void Builder::checkRecords(const std::string& function, const std::string& word, const std::string& model) {
	const auto found = out_.models.find(model);
	if(found == out_.models.end())
		return say(function, "(" + word + " \"" + model + "\"): there is no such model", true);
	if(word == "record") return;
	const auto entry = std::ranges::find(out_.code.entries(), function, &lisp::Entry::name);
	const std::string file = entry == out_.code.entries().end() ? "" : placed(entry->file);
	if(!found->second.area.empty() && areaAndName(file).first != found->second.area) // one at the root is everyone's
		say(function,
		    "it writes \"" + model + "\", which the area " + found->second.area + " owns: call that area's service",
		    false);
}

} // namespace affresco::server
