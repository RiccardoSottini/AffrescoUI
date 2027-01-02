/// @file
/// What a definition's code may do, followed through every function it calls: what its contract's hints are derived
/// from, so that they can't flatter it (RFC 0009 section 8).

#include "affresco/server/Forms.hpp"
#include "ProgramParts.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <utility>
#include <vector>

namespace affresco::server {

namespace {

/// The parts of a workflow a step has before its options: `(step charge "Charges the card." body)`.
constexpr std::size_t stepParts = 4;

/// Every word and text a form holds, however deep. @param form The form. @param words Gets the words.
/// @param texts Gets the texts.
void namesIn(Form form, std::set<std::string>& words, std::set<std::string>& texts) {
	while(!form.text.empty() && (form.starts('#') || form.starts('~') || form.starts('\'') || form.starts('`')))
		form.text.erase(0, 1);
	if(form.starts('(') || form.starts('[') || form.starts('{')) {
		for(Form& part : inside(form)) namesIn(std::move(part), words, texts);
	} else if(std::optional<std::string> text = textOf(form)) {
		texts.insert(*std::move(text));
	} else {
		words.insert(form.text);
	}
}

/// Every step a form holds, however deep. @param form The form. @param steps Gets their parts.
void stepsIn(const Form& form, std::vector<std::vector<Form>>& steps) {
	if(!form.starts('(') && !form.starts('[')) return;
	std::vector<Form> parts = inside(form);
	if(parts.size() >= stepParts && parts.front().text == "step") {
		steps.push_back(std::move(parts));
		return;
	}
	for(const Form& part : parts) stepsIn(part, steps);
}

/// Follows a definition's code, function by function.
class Follower {
public:
	/// Starts one. @param program What the program holds. @param found Gets what the code may do.
	Follower(const Program::Impl& program, Effects& found) : program_(program), found_(found) {}

	/// Follows a name, and all it uses. @param name A definition's address in the code.
	void follow(const std::string& name) {
		if(!seen_.insert(name).second) return;
		const auto uses = program_.code.namesUsed().find(name);
		if(uses == program_.code.namesUsed().end()) return;
		const std::set<std::string> used(uses->second.begin(), uses->second.end());
		const auto calls = program_.code.namedCalls().find(name);
		if(calls == program_.code.namedCalls().end()) does(used, {});
		else does(used, calls->second);
		for(const std::string& next : used) follow(next);
	}
	/// Follows a piece of code that is no definition of its own. @param form It.
	void follow(const Form& form) {
		std::set<std::string> used;
		lisp::CallsByName calls;
		std::set<std::string> texts;
		namesIn(form, used, texts);
		for(const std::string& word : used) calls.texts[word] = {texts.begin(), texts.end()};
		does(used, calls);
		for(const std::string& next : used) follow(next);
	}

private:
	/// Notes what one piece of code does. @param used The names it uses. @param calls Those it calls with a text.
	void does(const std::set<std::string>& used, const lisp::CallsByName& calls) {
		for(const char* word : {"insert", "update-record", "delete"})
			if(used.contains(word)) add(found_.writes, models(), {}, calls, word);
		if(used.contains("enqueue")) add(found_.queues, named("defresource", "queue"), used, calls, "enqueue");
		if(used.contains("publish")) add(found_.topics, named("deftopic"), used, calls, "publish");
		if(used.contains("start")) add(found_.workflows, named("defworkflow"), used, calls, "start");
		if(used.contains("request")) add(found_.operations, operations(), {}, calls, "request");
		if(!used.contains("run")) return;
		std::set<std::string> commands;
		add(commands, named("defcommand"), used, calls, "run");
		for(const std::string& command : commands) follow(program_.commands.at(command).function);
	}
	/// Adds the names a word was called with: those written out, or every one if none is.
	/// @param to Gets them. @param all Every one there is. @param used The names the code uses. @param calls Its calls.
	/// @param word The word.
	static void add(std::set<std::string>& to, const std::set<std::string>& all, const std::set<std::string>& used,
	                const lisp::CallsByName& calls, const std::string& word) {
		std::set<std::string> said;
		const auto texts = calls.texts.find(word);
		const auto keep = [&](const std::string& name) {
			if(all.contains(name)) said.insert(name);
		};
		if(texts != calls.texts.end()) std::ranges::for_each(texts->second, keep);
		std::ranges::for_each(used, keep);
		const bool worked = said.empty() || (used.empty() && calls.otherwise.contains(word));
		to.insert(worked ? all.begin() : said.begin(), worked ? all.end() : said.end());
	}
	/// The names of a word's definitions. @param kind The word. @param is Of resources, their kind. @return They.
	[[nodiscard]] std::set<std::string> named(std::string_view kind, std::string_view is = {}) const {
		std::set<std::string> names;
		for(const Definition& definition : program_.definitions)
			if(definition.kind == kind && (is.empty() || definition.options.value("is", "") == is))
				names.insert(definition.name);
		return names;
	}
	/// Every model. @return Their names.
	[[nodiscard]] std::set<std::string> models() const {
		std::set<std::string> names;
		for(const auto& [name, model] : program_.models) names.insert(name);
		return names;
	}
	/// Every connection's operation. @return `payments.charge`...
	[[nodiscard]] std::set<std::string> operations() const {
		std::set<std::string> names;
		for(const Definition& definition : program_.definitions) {
			if(definition.kind != "defconnection") continue;
			const json& all = definition.options.value("operations", json::object());
			for(const auto& [name, operation] : all.items()) names.insert(definition.name + "." + name);
		}
		return names;
	}

	const Program::Impl& program_; ///< What the program holds.
	Effects& found_;               ///< What was found.
	std::set<std::string> seen_;   ///< The names followed.
};

/// Finds the sentences of what reaches outside.
class Outside {
public:
	/// Starts one. @param program What the program holds.
	explicit Outside(const Program::Impl& program) : program_(program) {}

	/// Follows what some code leaves for others to do. @param effects What it does.
	void left(const Effects& effects) {
		for(const Definition& definition : program_.definitions) {
			const auto from = definition.options.value("from", json());
			const bool works =
			    definition.kind == "defworker" && from.is_string() &&
			    (effects.queues.contains(from.get<std::string>()) || effects.topics.contains(from.get<std::string>()));
			if(works) work(definition);
			if(definition.kind == "defworkflow" && effects.workflows.contains(definition.name)) work(definition);
		}
	}
	/// What was found. @return The sentences, each once, in the order found.
	std::vector<std::string> said() { return std::move(said_); }

private:
	/// Adds a worker's sentence, or a workflow's steps', if they reach outside. @param definition Which.
	void work(const Definition& definition) {
		if(!seen_.insert(definition.name).second) return;
		std::vector<std::vector<Form>> steps;
		if(definition.kind == "defworkflow") stepsIn(sourceOf(definition), steps);
		bool found = false;
		for(const std::vector<Form>& parts : steps) {
			Effects effects;
			Follower(program_, effects).follow(parts[3]);
			if(!reaches(effects)) continue;
			found = true;
			say(textOf(parts[2]).value_or(definition.about));
		}
		if(found) return;
		Effects effects;
		Follower(program_, effects).follow(definition.function);
		if(reaches(effects)) say(definition.about);
	}
	/// Whether some code calls a connection, or leaves work that does. @param effects What it does. @return Whether.
	[[nodiscard]] bool reaches(const Effects& effects) const {
		if(!effects.operations.empty()) return true;
		Outside further(program_);
		further.seen_ = seen_;
		further.left(effects);
		return !further.said_.empty();
	}
	/// A definition's own text, as a form. @param definition It. @return It.
	[[nodiscard]] Form sourceOf(const Definition& definition) const {
		const json& files = program_.document["program"];
		const json& file = files.at(json::json_pointer(definition.address.substr(prefix.size())).parent_pointer());
		return formsOfFile(file.at(definition.name).get_ref<const std::string&>(), definition.file).back();
	}
	/// Adds a sentence, once. @param sentence It.
	void say(const std::string& sentence) {
		if(!std::ranges::contains(said_, sentence)) said_.push_back(sentence);
	}

	/// What an address starts with, before its place in the document's program.
	static constexpr std::string_view prefix = "/server/program";
	const Program::Impl& program_;  ///< What the program holds.
	std::set<std::string> seen_;    ///< The work followed.
	std::vector<std::string> said_; ///< See said().
};

} // namespace

Effects Program::effects(const Definition& definition) const {
	Effects found;
	Follower(*impl_, found).follow(definition.function);
	return found;
}

std::vector<std::string> Program::outside(const Definition& definition) const {
	Outside found(*impl_);
	found.left(effects(definition));
	return found.said();
}

} // namespace affresco::server
