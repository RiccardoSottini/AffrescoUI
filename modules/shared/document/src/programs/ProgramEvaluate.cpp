/// @file
/// The loop of a running program (RFC 0005, stage 4): evaluating a form is submitting a revision, a text
/// arriving from elsewhere is a proposal, and describing what is defined obeys read masks.

#include "Programs.hpp"
#include "ProgramForms.hpp"
#include "ProgramScopes.hpp"

#include "Engine.hpp"
#include "NodeKeys.hpp"

#include <affresco/lisp/Document.hpp>


#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format {

std::string fileHolding(const json& section, const std::string& name) {
	for(const auto& [file, entries] : section.items())
		if(entries.is_object() && entries.contains(name)) return file;
	return "";
}

std::string headOf(std::string_view text) {
	constexpr std::string_view space = " \t\r\n,";
	if(!text.starts_with('(')) return "";
	const std::size_t start = text.find_first_not_of(space, 1);
	if(start == std::string_view::npos) return "";
	const std::size_t end = text.find_first_of(" \t\r\n,()[]{}\"", start);
	return std::string(text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
}

std::string addressOf(const std::string& form) {
	const std::vector<lisp::Entry> entries = lisp::splitEntries(form, "");
	if(entries.size() != 1) fail("evaluate", "expected one form");
	return entries.front().name;
}

namespace {

static_assert(Programs::maxEvaluatedBytes == std::size_t{4} * lisp::maxEntryBytes,
              "one evaluation takes what a file of a person's definitions takes");

/// What a text too long to evaluate is told.
constexpr std::string_view textTooLong = "the text is longer than a program's file may be";

/// A JSON Pointer's segment.
/// @param name The name.
/// @return It, escaped.
std::string pointerSegment(std::string_view name) {
	std::string segment;
	for(const char c : name) {
		if(c == '~') segment += "~0";
		else if(c == '/') segment += "~1";
		else segment += c;
	}
	return segment;
}

/// The operations that set definitions in a program: each in the file that has it, else a given one.
/// @param section The program's section.
/// @param definitions Each definition's address and text.
/// @param file The file for those with none.
/// @return The patch.
json definitionPatch(const json& section, const std::vector<std::pair<std::string, std::string>>& definitions,
                     const std::string& file) {
	json patch = json::array();
	bool fileAdded = section.contains(file);
	for(const auto& [name, text] : definitions) {
		std::string holder = fileHolding(section, name);
		if(holder.empty()) {
			holder = file;
			if(!fileAdded) {
				patch.push_back(
				    {{"op", "add"}, {"path", "/program/" + pointerSegment(file)}, {"value", json::object()}});
				fileAdded = true;
			}
		}
		patch.push_back({{"op", "add"},
		                 {"path", "/program/" + pointerSegment(holder) + "/" + pointerSegment(name)},
		                 {"value", text}});
	}
	return patch;
}

/// Rethrows an error in one form's own text as one at its place in the whole text it came from; any other error
/// (one in a program's file, or with no place) as it is. Only called from a catch block.
/// @param error The error.
/// @param form The form, with its place in the text.
[[noreturn]] void rethrowAtForm(const lisp::LispError& error, const lisp::FormAt& form) {
	if(error.file() != Programs::evaluatedName || error.line() == 0) throw;
	throw lisp::LispError(error.file(), form.line - 1 + error.line(),
	                      error.line() == 1 ? form.column - 1 + error.column() : error.column(), error.definition(),
	                      error.message(), error.exhausted());
}

/// An evaluation that went wrong, and where, if the place is in the text.
/// @param error The error.
/// @return It.
Programs::Evaluated failedAt(const lisp::LispError& error) {
	const bool inText = error.file() == Programs::evaluatedName;
	return {.printed = {},
	        .error = error.message(),
	        .proposal = std::nullopt,
	        .values = {},
	        .line = inText ? error.line() : 0,
	        .column = inText ? error.column() : 0};
}

/// An evaluation that went wrong with no place in the text.
/// @param why Why.
/// @return It.
Programs::Evaluated failedWith(std::string why) {
	return {.printed = {}, .error = std::move(why), .proposal = std::nullopt, .values = {}, .line = 0, .column = 0};
}

/// Reads a text's value as a list of definitions, for what arrives from elsewhere: a Lisp text, or a change set.
/// @param value The text, or the change set.
/// @param section The program's section.
/// @param file The file for definitions that have none.
/// @return The patch.
/// @throws DocumentError If it is neither.
json patchOfArrival(const json& value, const json& section, const std::string& file) {
	if(value.is_object() && value.value("format", "") == "affrescoui-changes") {
		json patch = json::array();
		const auto revisions = value.find("revisions");
		if(revisions == value.end() || !revisions->is_array()) fail("propose", "a change set holds revisions");
		for(const json& revision : *revisions) {
			const auto ops = revision.find("patch");
			if(!revision.is_object() || ops == revision.end() || !ops->is_array())
				fail("propose", "each revision of a change set holds a patch");
			patch.insert(patch.end(), ops->begin(), ops->end());
		}
		return patch;
	}
	if(!value.is_string()) fail("propose", "expected Lisp text or a change set");
	std::vector<std::pair<std::string, std::string>> definitions;
	for(const lisp::FormAt& form : lisp::formsOf(value.get_ref<const std::string&>(), file)) {
		if(form.kind.empty())
			fail("propose", "a file that arrives holds definitions: what it runs by itself isn't one");
		definitions.emplace_back(form.name, form.text);
	}
	return definitionPatch(section, definitions, file);
}

/// Refuses an "evaluate" step that isn't on the person's own press, or has nothing to evaluate in.
/// @param s The step.
void checkEvaluateStep(const Running& s) {
	const Engine& engine = s.steps.engine();
	const std::string& where = s.where;
	if(!engine.personPressing())
		fail(where, "\"evaluate\" runs only from the person's own input: a key or a click, never a timer, a watch, a "
		            "key pressed for the screen or a handler that fires by itself");
	if(const std::optional<std::string> why = engine.programs.refusalToEvaluate()) fail(where, *why);
}

/// An evaluation waiting for its end: what it runs, and what `then` gets.
struct Pending {
	std::string text;                       ///< The text.
	std::string file;                       ///< The file for a definition no file has.
	json event;                             ///< The event.
	std::shared_ptr<Scope> outcome;         ///< What `then` reads: `result`, `error`, `proposal`.
	std::function<void()> then;             ///< The step's `then`.
	std::optional<StepAuthority> authority; ///< Who led to the step.
	bool hasThen = false;                   ///< Whether the step has a `then`: else an error is reported.
};

/// Gives `then` what an evaluation gave.
/// @param engine The runtime.
/// @param evaluated What it gave.
/// @param pending The evaluation.
void finish(Engine& engine, const Programs::Evaluated& evaluated, const Pending& pending) {
	pending.outcome->vars = {{"result", evaluated.printed},
	                         {"error", evaluated.error ? json(*evaluated.error) : json()},
	                         {"proposal", evaluated.proposal ? json(*evaluated.proposal) : json()}};
	if(evaluated.error && !pending.hasThen) engine.report(*evaluated.error);
	pending.then();
	engine.requestStateUpdate();
}

/// An evaluation that runs nothing, and why.
/// @param why Why.
/// @return It.
Programs::Evaluated nothingRan(std::string why) { return failedWith(std::move(why)); }

/// What the person is asked about a text they didn't type.
/// @param text The text.
/// @return The question.
Question questionAbout(const std::string& text) {
	const auto lines = std::ranges::count(text, '\n') + (text.empty() || text.back() == '\n' ? 0 : 1);
	return {.title = "Run this as you?",
	        .message =
	            "You didn't type this here, so it has none of your authority. Running it gives it yours, this once. "
	            "It is " +
	            std::to_string(lines) + (lines == 1 ? " line" : " lines") + ": read all of it.",
	        .text = text,
	        .accept = "Run as Me",
	        .decline = "Don't Run"};
}

/// What the person's answer gives: the text run as theirs, or nothing, and why.
/// @param engine The runtime.
/// @param accepted Their answer.
/// @param pending The evaluation.
/// @param shown The program when they were asked.
/// @return What it gave.
Programs::Evaluated answered(Engine& engine, bool accepted, const Pending& pending, const json& shown) {
	if(!accepted) return nothingRan("you said no, so nothing ran");
	if(engine.versions.previewing()) return nothingRan("a proposal is being previewed, so nothing ran: end that first");
	// What it calls is what the person saw it call: a program changed meanwhile could make it mean something else
	if(engine.versions.sourceDocument().value("program", json()) != shown)
		return nothingRan("the program changed while you were asked, so nothing ran: evaluate it again");
	return engine.programs.evaluateConfirmed(pending.text, pending.file, engine.rootSender(), pending.event,
	                                         *pending.outcome);
}

/// Asks the person, in a question the window draws itself, whether a text they didn't type runs as theirs;
/// their answer finishes the evaluation.
/// @param engine The runtime.
/// @param pending The evaluation.
void ask(Engine& engine, const std::shared_ptr<Pending>& pending) {
	if(const std::optional<std::string> hidden = hiddenCharacter(pending->text))
		return finish(engine, nothingRan(*hidden), *pending);
	json shown = engine.versions.sourceDocument().value("program", json());
	// NOLINTNEXTLINE(bugprone-exception-escape): what an answer throws, the window's caller reports, as with any task
	const std::uint64_t id =
	    engine.confirm(questionAbout(pending->text), [&engine, pending, shown = std::move(shown)](bool yes) {
		    engine.programs.setQuestion(0);
		    if(!engine.loop) return;
		    const AuthorityScope holder(engine, pending->authority ? &*pending->authority : nullptr);
		    const DocumentContext::BudgetScope budget(engine.document);
		    finish(engine, answered(engine, yes, *pending, shown), *pending);
	    });
	if(id == 0)
		return finish(engine, nothingRan("a question waits for your answer already: answer it first"), *pending);
	engine.programs.setQuestion(id);
}

/// Runs an "evaluate" step: reads the text now, and evaluates it after the event, as revisions are.
/// @param s The step.
void evaluateStep(const Running& s) {
	checkEvaluateStep(s);
	Engine& engine = s.steps.engine();
	const std::string& where = s.where;
	const std::string text = string(s.deciding("evaluate"), where + ".evaluate");
	if(text.size() > Programs::maxEvaluatedBytes) fail(where, std::string(textTooLong));
	const std::string file =
	    s.step.contains("file") ? string(s.deciding("file"), where + ".file") : std::string(Programs::defaultFile);
	const bool confirm = s.step.contains("confirm") && boolean(s.value("confirm"), where + ".confirm");
	const SharedScope kept = s.kept();
	const auto pending = std::make_shared<Pending>(
	    Pending{.text = text,
		        .file = file,
		        .event = s.event,
		        .outcome = std::make_shared<Scope>(Scope{kept.get(), kept, json::object(), {}, {}}),
		        .then = {},
		        .authority = engine.authority ? std::optional<StepAuthority>(*engine.authority) : std::nullopt,
		        .hasThen = s.step.contains("then")});
	pending->then =
	    s.steps.later(s.step.value("then", json::array()), s.sender, s.event, pending->outcome, where + ".then");
	// NOLINTNEXTLINE(bugprone-exception-escape): what a task throws, the scheduler's caller reports, as with any step
	engine.scheduler.defer([&engine, pending, sender = &s.sender, confirm] {
		if(!engine.loop) return;
		if(confirm && engine.programs.untyped(pending->text)) return ask(engine, pending);
		Sender& from = *engine.senderFor(sender);
		const AuthorityScope holder(engine, pending->authority ? &*pending->authority : nullptr);
		const DocumentContext::BudgetScope budget(engine.document);
		finish(engine, engine.programs.evaluate(pending->text, pending->file, from, pending->event, *pending->outcome),
		       *pending);
	});
}

/// Runs a "propose" step: Lisp text or a change set, from a file or anywhere else, becomes a proposal in the
/// name of where it came from, never the person's own typing.
/// @param s The step.
void proposeStep(const Running& s) {
	Engine& engine = s.steps.engine();
	if(!engine.programs.hasProgram()) fail(s.where, "this screen has no program, so there is nothing to propose to");
	const json value = s.value("propose");
	const std::string name = s.step.contains("as") ? string(s.deciding("as"), s.where + ".as") : "file";
	const std::string file =
	    s.step.contains("file") ? string(s.value("file"), s.where + ".file") : std::string(Programs::defaultFile);
	const json& source = engine.versions.sourceDocument();
	RevisionResult result;
	try {
		result =
		    engine.versions.propose({{"author", "plugin:" + name},
			                         {"message", "Load " + name},
			                         {"patch", patchOfArrival(value, source.value("program", json::object()), file)}});
	} catch(const DocumentError& error) { // text that can't be read, or that runs by itself: no proposal
		result.status = RevisionStatus::Rejected;
		result.error = error.what();
	}
	Scope outcome = s.with(json::object(), s.told());
	if(result.status == RevisionStatus::Rejected) {
		outcome.vars = {{"error", result.error}};
		if(!s.step.contains("onError")) fail(s.where, result.error);
		s.run(s.step["onError"], outcome, s.where + ".onError");
		return;
	}
	outcome.vars = {{"proposal", result.proposal}};
	if(s.step.contains("then")) s.run(s.step["then"], outcome, s.where + ".then");
}

/// Runs an "exportChanges" step: the commits on main that touch a path, as a change set.
/// @param s The step.
void exportChangesStep(const Running& s) {
	const Engine& engine = s.steps.engine();
	const std::string name = string(s.value("exportChanges"), s.where + ".exportChanges");
	json changes = engine.versions.exportChanges(s.step.contains("from") ? s.value("from") : json(0), name);
	if(s.step.contains("only")) {
		const std::string only = string(s.value("only"), s.where + ".only");
		json kept = json::array();
		for(const json& revision : changes["revisions"]) {
			const json& patch = revision["patch"];
			const auto within = [&](const json& op) { return op.value("path", std::string()).starts_with(only); };
			if(!patch.empty() && std::ranges::all_of(patch, within)) kept.push_back(revision);
		}
		changes["revisions"] = std::move(kept);
	}
	engine.document.spendBytes(changes, s.where + ".into");
	s.store("into", changes, {std::string()}); // it holds what the versions' authors wrote
}

/// Runs a step of the loop.
/// @param s The step.
/// @return std::nullopt if it isn't one, else true.
std::optional<bool> runLoopStep(const Running& s) {
	if(s.step.contains("evaluate")) {
		evaluateStep(s);
	} else if(s.step.contains("propose")) {
		s.steps.checkControl(s.where);
		proposeStep(s);
	} else if(s.step.contains("exportChanges")) {
		s.steps.checkControl(s.where);
		exportChangesStep(s);
	} else if(s.step.contains("runHooks")) {
		std::vector<json> arguments;
		MarkedParts parts;
		if(s.step.contains("with")) {
			const json with = s.value(s.step["with"], s.where + ".with", parts);
			if(!with.is_array()) fail(s.where + ".with", "expected a list: the hooks' arguments, in order");
			arguments.assign(with.begin(), with.end());
		}
		s.steps.engine().programs.runHooks(string(s.deciding("runHooks"), s.where + ".runHooks"), std::move(arguments),
		                                   s.sender, s.event, s.locals, s.where, parts);
	} else {
		return std::nullopt;
	}
	return true;
}

} // namespace

void registerLoopSteps(StepRegistry& registry) {
	registry.add({.name = "loop",
	              .steps = {{.name = "evaluate",
	                         .keys = {"file", "confirm", "then"},
	                         .about = "Evaluates Lisp text in the document's program.",
	                         .kind = StepKind::Review,
	                         .control = true,
	                         .homeOnly = true,
	                         .hostOnly = true},
	                        {.name = "propose",
	                         .keys = {"as", "file", "then", "onError"},
	                         .about = "Proposes Lisp text or a change set as a change of the document.",
	                         .control = true,
	                         .homeOnly = true,
	                         .hostOnly = true},
	                        {.name = "exportChanges",
	                         .keys = {"from", "only", "into"},
	                         .about = "Writes the commits after one as a change set.",
	                         .control = true,
	                         .homeOnly = true,
	                         .hostOnly = true},
	                        {.name = "runHooks",
	                         .keys = {"with"},
	                         .about = "Runs the functions a program added to a hook point.",
	                         .kind = StepKind::Free,
	                         .stays = true}},
	              .run = runLoopStep});
}

void Programs::noteTyped(const std::string& place, const json& before, const json& after) {
	if(!live_ || !after.is_string()) return; // only a program evaluates anything
	static const std::string nothing;
	typed_.typed(place, before.is_string() ? before.get_ref<const std::string&>() : nothing,
	             after.get_ref<const std::string&>());
}

Programs::FormsRead Programs::readForms(const std::vector<lisp::FormAt>& forms, Sender& sender, const json& event,
                                        const Scope& locals) {
	FormsRead read;
	const Entered entered(*this, {&sender, &event, &locals});
	lisp::Interpreter& interpreter = entered.interpreter();
	for(const lisp::FormAt& form : forms) {
		bool defines = !form.kind.empty();
		try {
			defines = defines || interpreter.expandsToDefinition(form.text);
		} catch(const lisp::LispError& error) {
			rethrowAtForm(error, form);
		}
		read.defining.push_back(defines);
		if(!defines) {
			read.expressions.push_back(form);
			read.lastName.clear();
			continue;
		}
		read.lastName = form.kind.empty() ? addressOf(form.text) : form.name;
		read.definitions.emplace_back(read.lastName, form.text);
	}
	return read;
}

Programs::Evaluated Programs::proposeUntyped(const FormsRead& read, const std::string& file) {
	Evaluated out;
	if(!read.expressions.empty()) {
		out.error = "this text isn't what you typed here, so it doesn't run: what runs as you is what you type";
		return out;
	}
	if(read.definitions.empty()) return out;
	const RevisionResult result = engine_.versions.propose(
	    {{"author", "plugin:evaluated"},
		 {"message", "Evaluate " + read.definitions.back().first},
		 {"patch", definitionPatch(engine_.versions.sourceDocument().value("program", json::object()), read.definitions,
		                           file)}});
	if(result.status == RevisionStatus::Rejected) {
		out.error = result.error;
		return out;
	}
	out.proposal = result.proposal;
	out.printed = "proposal " + std::to_string(result.proposal) +
	              " waits for your review: this text isn't what you typed here, so it isn't yours";
	return out;
}

Programs::Evaluated Programs::runTyped(const FormsRead& read, const std::string& file, Sender& sender,
                                       const json& event, const Scope& locals, std::string_view origin,
                                       bool fromEditor) {
	Evaluated out;
	for(const auto& [name, text] : read.definitions) {
		const StepKind kind = fromEditor ? stepKind(stepOfWord(name)) : StepKind::None;
		if(kind == StepKind::Control || kind == StepKind::Review) {
			out.error = "\"" + name +
			            "\" is named like a step: only the app's own file may define one, since the "
			            "program's code calling it would call the definition instead";
			return out;
		}
	}
	if(!read.definitions.empty()) {
		std::string message = "Evaluate " + read.definitions.back().first;
		if(!origin.empty()) message.append(" (").append(origin).append(")");
		const json revision = {
		    {"author", "user"},
		    {"message", std::move(message)},
		    {"patch", definitionPatch(engine_.versions.sourceDocument().value("program", json::object()),
			                          read.definitions, file)}};
		if(const std::optional<std::string> refused = engine_.versions.commitOwnInput(revision)) {
			out.error = *refused;
			return out;
		}
	}
	out.printed = read.lastName;
	const Entered entered(*this, {&sender, &event, &locals});
	lisp::Interpreter& interpreter = entered.interpreter();
	ownInput_ = true;
	/// Ends the person's own input with the evaluation, whatever ends it.
	class Own {
	public:
		/// Remembers the flag, @p flag.
		explicit Own(bool& flag) : flag_(flag) {}
		/// Clears it.
		~Own() { flag_ = false; }
		Own(const Own&) = delete;
		Own& operator=(const Own&) = delete;
		Own(Own&&) = delete;
		Own& operator=(Own&&) = delete;

	private:
		bool& flag_; ///< The flag.
	};
	const Own own(ownInput_);
	std::vector<std::string> printed;
	printed.reserve(read.expressions.size());
	for(const lisp::FormAt& expression : read.expressions) {
		try {
			out.printed = interpreter.print(interpreter.evaluate(expression.text, std::string(evaluatedName), "user"));
		} catch(const lisp::LispError& error) {
			rethrowAtForm(error, expression);
		}
		printed.push_back(out.printed);
	}
	auto definition = read.definitions.begin();
	auto value = printed.begin();
	out.values.reserve(read.defining.size());
	for(const bool defines : read.defining) out.values.push_back(defines ? (definition++)->first : *value++);
	return out;
}

Programs::Evaluated Programs::evaluate(const std::string& text, const std::string& file, Sender& sender,
                                       const json& event, const Scope& locals) {
	try {
		const std::vector<lisp::FormAt> forms = lisp::formsOf(text, std::string(evaluatedName));
		const json& state = engine_.versions.state();
		// Only what the person's own keystrokes made is theirs: anything else can have been written by anyone
		const bool typed =
		    std::ranges::all_of(forms, [&](const lisp::FormAt& form) { return typed_.holds(form.text, state); });
		const FormsRead read = readForms(forms, sender, event, locals);
		return typed ? runTyped(read, file, sender, event, locals) : proposeUntyped(read, file);
	} catch(const lisp::LispError& error) {
		return failedAt(error);
	} catch(const DocumentError& error) {
		return failedWith(error.what());
	}
}

bool Programs::untyped(const std::string& text) {
	try {
		const std::vector<lisp::FormAt> forms = lisp::formsOf(text, std::string(evaluatedName));
		const json& state = engine_.versions.state();
		return !forms.empty() &&
		       !std::ranges::all_of(forms, [&](const lisp::FormAt& form) { return typed_.holds(form.text, state); });
	} catch(const DocumentError&) { // LispError too: evaluate() says what is wrong with it
		return false;
	}
}

Programs::Evaluated Programs::evaluateConfirmed(const std::string& text, const std::string& file, Sender& sender,
                                                const json& event, const Scope& locals, std::string_view origin,
                                                bool fromEditor) {
	try {
		const FormsRead read = readForms(lisp::formsOf(text, std::string(evaluatedName)), sender, event, locals);
		return runTyped(read, file, sender, event, locals, origin, fromEditor);
	} catch(const lisp::LispError& error) {
		return failedAt(error);
	} catch(const DocumentError& error) {
		return failedWith(error.what());
	}
}

Programs::Evaluated Programs::evaluateFile(const std::string& text, const std::string& file, Sender& sender,
                                           const json& event, const Scope& locals, std::string_view origin) {
	try {
		return evaluateFileForms(text, file, sender, event, locals, origin);
	} catch(const lisp::LispError& error) {
		return failedAt(error);
	} catch(const DocumentError& error) {
		return failedWith(error.what());
	}
}

Programs::Evaluated Programs::evaluateFileForms(const std::string& text, const std::string& file, Sender& sender,
                                                const json& event, const Scope& locals, std::string_view origin) {
	const std::string name(evaluatedName);
	FormsRead read;
	{
		const Entered entered(*this, {&sender, &event, &locals});
		lisp::Interpreter& interpreter = entered.interpreter();
		for(const lisp::FormAt& form : lisp::formsOf(text, name)) {
			if(!form.kind.empty() || interpreter.expandsToDefinition(form.text)) continue;
			// What the loader takes out of a file before reading its definitions (lisp::readDocument())
			if(const std::string head = headOf(form.text); head == "include" || head == "ns") continue;
			throw lisp::LispError(name, form.line, form.column, "",
			                      "this form isn't a definition, and a program's file holds definitions only", false);
		}
	}
	const json document = lisp::readDocument(text, std::filesystem::path(defaultFile), name);
	const json entries = document.value("program", json::object()).value(name, json::object());
	const json section = engine_.versions.sourceDocument().value("program", json::object());
	Evaluated out;
	for(const auto& [address, entry] : entries.items()) {
		if(address == lisp::namespaceEntry || !entry.is_string()) continue;
		out.values.push_back(address);
		const std::string holder = fileHolding(section, address);
		// One the program has as it is stays as it is: the revision holds only what changed
		if(!holder.empty() && section[holder].value(address, json()) == entry) continue;
		read.definitions.emplace_back(address, entry.get<std::string>());
	}
	if(read.definitions.empty()) return out;
	read.defining.assign(read.definitions.size(), true);
	read.lastName = read.definitions.back().first;
	Evaluated ran = runTyped(read, file, sender, event, locals, origin, true);
	if(!ran.error) ran.values = std::move(out.values);
	return ran;
}

std::optional<std::string> Programs::refusalToEvaluate() const {
	if(engine_.asks.deciding()) return "an agent's reply runs this action: a reply is never the person's input";
	if(engine_.versions.previewing()) return "a proposal is being previewed: end that first";
	if(!hasProgram()) return "this screen has no program, so there is nothing to evaluate in";
	return std::nullopt;
}

void Programs::dismissQuestion() {
	if(question_ != 0) engine_.dismissQuestion(std::exchange(question_, 0));
}

} // namespace affresco::format
