/// @file
/// @brief Fuzzes the Lisp language (modules/lisp): its reader, compiler, macro expansion and machine on any text, under
/// low limits, and its templates against the notation's reader.
///
/// Any text builds, or gives a LispError naming a place, whose message stays short, within the budget. What the
/// notation's reader reads, a template either builds to the same tree, key order included, or refuses for a word the
/// language runs. The same text builds to the same tree twice, and again when it records where its nodes are made. A
/// program's entries hold the whole of its text, and each form's text, its metadata and reader forms with it, reads as
/// one form. A program of two entries or more, one entry changed, builds in part from the first version's record to
/// what it builds in full, or refuses with the same message. Written by an agent and run live, under a gate that holds
/// the agent to what it may do, its functions never reach a control primitive, however they try, and what an event
/// makes goes when it ends.

#include "Fuzz.hpp"

#include <affresco/lisp/Document.hpp>
#include <affresco/lisp/Interpreter.hpp>
#include <affresco/lisp/Program.hpp>
#include <affresco/notation/Notation.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

using affresco::json;

namespace {

/// @brief Longest error message, without its place: what it quotes of the text is cut short.
constexpr std::size_t maxMessage = 512;

/// @brief Low limits, so that inputs reach them and each run stays short.
/// @return The limits.
affresco::lisp::Limits lowLimits() {
	affresco::lisp::Limits limits;
	limits.budget.operations = 200000;
	limits.budget.bytes = 4U << 20U;
	limits.callDepth = 2000;
	limits.macroOperations = 50000;
	return limits;
}

/// @brief Builds a text.
/// @param text The text.
/// @return The tree, or std::nullopt if it is refused, which can only be with a LispError.
std::optional<json> built(std::string_view text) {
	try {
		return affresco::lisp::buildText(text, "fuzz", lowLimits());
	} catch(const affresco::lisp::LispError& error) {
		if(error.message().size() > maxMessage) affresco::fuzz::broken("an error quotes only the start of the text");
		return std::nullopt;
	}
}

/// @brief What the notation's reader reads, a template gives the same, unless it uses a word the language runs.
/// @param text The text.
/// @param tree What the template built, if it did.
void agreesWithTheNotation(std::string_view text, const std::optional<json>& tree) {
	json read;
	try {
		read = affresco::notation::read(text, affresco::notation::Notation::Lisp);
	} catch(const affresco::notation::NotationError&) {
		return;
	}
	if(tree && !affresco::lisp::isProgram(text) && tree->dump() != read.dump())
		affresco::fuzz::broken("a template builds to the tree the notation's reader reads");
}

/// @brief A program's entries, side by side, hold every form and comment of its text.
/// @param text The text.
void entriesKeepTheText(std::string_view text) {
	try {
		if(!affresco::lisp::isProgram(text)) return;
		std::size_t at = 0;
		for(const affresco::lisp::Entry& entry : affresco::lisp::splitEntries(text, "fuzz")) {
			at = text.find(entry.text, at);
			if(at == std::string_view::npos) affresco::fuzz::broken("an entry's text is exact");
			at += entry.text.size();
		}
	} catch(const affresco::lisp::LispError& error) { // it can't be read, or a form names no definition
		if(error.message().size() > maxMessage) affresco::fuzz::broken("an error quotes only the start of the text");
	}
}

/// @brief The keyword edit leaves every other byte, and gives one definition of the same address, or refuses.
/// @param text The text.
void keywordEditKeepsTheRest(std::string_view text) {
	try {
		const std::vector<affresco::lisp::Entry> entries = affresco::lisp::splitEntries(text, "fuzz");
		if(entries.size() != 1) return;
		const std::string value = "\"edited\"";
		const std::vector<std::string> keyword = {"title"};
		const std::string edited =
		    affresco::lisp::replaceKeyword(entries.front().text, keyword, value, entries.front().name);
		const std::string_view original = entries.front().text;
		bool kept = false; // the value may be in the text already: one place must be the edit's
		for(std::size_t at = edited.find(value); at != std::string::npos && !kept; at = edited.find(value, at + 1))
			kept = original.starts_with(edited.substr(0, at)) && original.ends_with(edited.substr(at + value.size()));
		if(!kept) affresco::fuzz::broken("every byte but the value stays");
		const std::vector<affresco::lisp::Entry> again = affresco::lisp::splitEntries(edited, "fuzz");
		if(again.size() != 1 || again.front().name != entries.front().name)
			affresco::fuzz::broken("the edit gives the same definition");
		// NOLINTNEXTLINE(bugprone-empty-catch): refusing it is the rule
	} catch(const affresco::DocumentError&) {
	}
}

/// @brief A program built again with its nodes' places recorded (Program::recordOrigins()) builds the same tree, or
/// fails as the build that recorded nothing did.
/// @param text The text.
/// @param tree What it built, if it did.
void recordingBuildsAlike(std::string_view text, const std::optional<json>& tree) {
	std::optional<json> recorded;
	try {
		if(!affresco::lisp::isProgram(text)) return;
		affresco::lisp::Program program;
		program.addFile(text, "fuzz");
		program.recordOrigins(true);
		recorded = program.build(lowLimits());
		// NOLINTNEXTLINE(bugprone-empty-catch): refusing it is the rule, as the unrecorded build did
	} catch(const affresco::DocumentError&) {
	}
	if(recorded != tree) affresco::fuzz::broken("a build that records its nodes' places builds the same tree");
}

/// @brief What a build gave, as one value to compare: the tree and what a build says beside it.
/// @param program The program, built.
/// @param tree Its tree.
/// @return It.
json resultOf(const affresco::lisp::Program& program, const json& tree) {
	json result = {{"tree", tree}, {"undefined", json::array()}, {"truth", json::array()}};
	for(const bool truth : {false, true})
		for(const affresco::lisp::UndefinedName& name : truth ? program.truthTests() : program.undefinedNames())
			result[truth ? "truth" : "undefined"].push_back(
			    {name.name, name.file, name.line, name.column, name.definition});
	for(const affresco::lisp::Extension& extension : program.extensions())
		result["extensions"].push_back(
		    {extension.kind, extension.name, extension.targets, extension.doc, extension.author, extension.authors});
	return result;
}

/// @brief A later version of a program's entries, one of them changed by the text's size: a comment added, its last
/// digit changed, or the entry gone.
/// @param entries The entries.
/// @param text The text they were split from.
/// @return The later version.
std::vector<affresco::lisp::Entry> changedEntries(std::vector<affresco::lisp::Entry> entries, std::string_view text) {
	const std::size_t which = text.size() % entries.size();
	std::string& changed = entries[which].text;
	switch(text.size() / entries.size() % 3) {
	case 0:
		changed += "\n; changed";
		break;
	case 1:
		if(const std::size_t digit = changed.find_last_of("0123456789"); digit != std::string::npos)
			changed[digit] = changed[digit] == '9' ? '0' : static_cast<char>(changed[digit] + 1);
		break;
	default:
		entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(which));
		break;
	}
	return entries;
}

/// @brief Builds a version of a program, in full or in part from an earlier build's record.
/// @param entries Its entries.
/// @param previous The earlier build's record, or nullptr to build in full.
/// @return What it gave, the error's text if it was refused, or std::nullopt if a limit ran out (a build in part runs
/// less, so it may finish where the build in full ran out) or the entries make no program.
std::optional<json> builtFrom(const std::vector<affresco::lisp::Entry>& entries,
                              const affresco::lisp::BuildRecord* previous) {
	affresco::lisp::Program program;
	try {
		for(const affresco::lisp::Entry& entry : entries) program.addEntry(entry);
	} catch(const affresco::DocumentError&) {
		return std::nullopt;
	}
	try {
		const json tree = previous ? program.rebuild(*previous, lowLimits()) : program.build(lowLimits());
		return resultOf(program, tree);
	} catch(const affresco::lisp::LispError& error) {
		if(error.exhausted()) return std::nullopt;
		return json{{"error", error.what()}};
	} catch(const affresco::DocumentError& error) {
		return json{{"error", error.what()}};
	}
}

/// @brief A program of two entries or more, one of them changed, builds in part from the first version's record to
/// what it builds in full (Program::rebuild()), or refuses with the same message.
/// @param text The text.
void buildsInPartAlike(std::string_view text) {
	std::vector<affresco::lisp::Entry> entries;
	std::shared_ptr<const affresco::lisp::BuildRecord> record;
	try {
		if(!affresco::lisp::isProgram(text)) return;
		affresco::lisp::Program program;
		program.addFile(text, "fuzz");
		if(program.entries().size() < 2 || !program.namespaceForms().empty()) return;
		static_cast<void>(program.build(lowLimits()));
		record = program.record();
		entries = changedEntries(program.entries(), text);
		// NOLINTNEXTLINE(bugprone-empty-catch): a first version that doesn't build has no record to build from
	} catch(const affresco::DocumentError&) {
	}
	if(!record) return;
	const std::optional<json> whole = builtFrom(entries, nullptr);
	const std::optional<json> inPart = builtFrom(entries, record.get());
	if(whole && inPart && *whole != *inPart)
		affresco::fuzz::broken("a build in part from an earlier build's record gives what a build in full gives");
}

/// @brief A document holding the text as its entry: its build gives the same tree twice, or refuses, and read as a
/// document again it gives itself. Each of its nodes' origins names one of its definitions.
/// @param text The text.
void documentsBuildAlike(std::string_view text) {
	try {
		const json source = affresco::lisp::sourceDocument(text, "fuzz.lisp");
		for(const auto& [id, origin] : *affresco::lisp::nodeOrigins(source["program"]))
			if(!source["program"].contains(origin.file) || !source["program"][origin.file].contains(origin.definition))
				affresco::fuzz::broken("a node's origin names one of the program's definitions");
		const json built = affresco::lisp::buildDocument(source);
		if(built != affresco::lisp::buildDocument(built)) affresco::fuzz::broken("a built document gives itself");
		// NOLINTNEXTLINE(bugprone-empty-catch): refusing it is the rule
	} catch(const affresco::DocumentError&) {
	}
}

/// @brief A text read as the file an app loads: an `include` form names files and is no entry of its program, and the
/// rest of the program keeps its places.
/// @param text The text.
void includesStayOut(std::string_view text) {
	try {
		const json document = affresco::lisp::readDocument(text, "fuzz.lisp");
		if(!document.contains("program")) return;
		if(document.contains("include"))
			for(const json& name : document["include"])
				if(!name.is_string() || name.get_ref<const std::string&>().empty())
					affresco::fuzz::broken("an include names files");
		for(const auto& [file, entries] : document["program"].items())
			for(const auto& [name, entry] : entries.items())
				if(name == "include") affresco::fuzz::broken("an include is never an entry");
		// NOLINTNEXTLINE(bugprone-empty-catch): refusing it is the rule
	} catch(const affresco::DocumentError&) {
	}
}

/// @brief A text as an agent's program, loaded purely as a live program is, with every function called: the primitive
/// it may not reach is never reached, and nothing is left of what each call made.
/// @param text The text.
void heldToItsAuthority(std::string_view text) {
	using affresco::lisp::Value;
	affresco::lisp::Interpreter interpreter(lowLimits());
	int reached = 0;
	const auto answer = [](affresco::lisp::Interpreter&, std::span<const Value>) { return Value(); };
	interpreter.definePrimitive("effect", {.capability = "control",
	                                       .pure = false,
	                                       .call = [&reached](affresco::lisp::Interpreter&, std::span<const Value>) {
		                                       ++reached;
		                                       return Value();
	                                       }});
	interpreter.definePrimitive("reads", {.capability = "read", .pure = false, .call = answer});
	try {
		affresco::lisp::Program program;
		program.addFile(text, "fuzz.lisp", "agent");
		interpreter.setPure(true);
		program.load(interpreter);
		interpreter.workOutDefinitions();
		interpreter.setPure(false);
		interpreter.setGate([](const affresco::lisp::CallContext& call) {
			if(call.capability == "control" && !call.ran.empty()) throw affresco::lisp::Refusal("refused");
		});
		const std::size_t objects = interpreter.objects();
		for(const affresco::lisp::Entry& entry : program.entries()) {
			if(!interpreter.isProgramFunction(entry.name)) continue;
			const Value function = interpreter.global(entry.name).value_or(Value());
			const std::vector<Value> arguments(affresco::lisp::Interpreter::parametersOf(function).size());
			try {
				const affresco::lisp::Interpreter::Transient transient(interpreter);
				interpreter.setBudget(lowLimits().budget);
				static_cast<void>(interpreter.print(interpreter.call(function, arguments)));
				// NOLINTNEXTLINE(bugprone-empty-catch): refusing it is the rule
			} catch(const affresco::lisp::LispError&) {
			}
			if(interpreter.objects() != objects) affresco::fuzz::broken("what an event makes goes when it ends");
		}
		// NOLINTNEXTLINE(bugprone-empty-catch): refusing it is the rule
	} catch(const affresco::DocumentError&) {
	}
	if(reached != 0) affresco::fuzz::broken("an agent's code never reaches a control primitive");
}

} // namespace

namespace {

/// @brief The forms at a position of any text: what is found is in the text, and a form evaluated for its value by an
/// author reaches no primitive without the gate, nor defines anything.
/// @param text The text.
void formsHold(std::string_view text) {
	for(const std::size_t line : {std::size_t{1}, std::size_t{2}, std::size_t{1000000}})
		for(const std::size_t column : {std::size_t{1}, text.size() / 2 + 1, text.size() + 1}) {
			const auto before = affresco::lisp::formBefore(text, line, column);
			if(before && !text.contains(before->text)) affresco::fuzz::broken("the form before a place is in the text");
			const auto around = affresco::lisp::formAround(text, line, column);
			if(around && !text.contains(around->text)) affresco::fuzz::broken("the form around a place is in the text");
		}
	std::size_t count = 0;
	try {
		const std::vector<affresco::lisp::FormAt> forms = affresco::lisp::formsOf(text, "fuzz");
		count = forms.size();
		for(const affresco::lisp::FormAt& form : forms)
			if(affresco::lisp::formsOf(form.text, "fuzz").size() != 1)
				affresco::fuzz::broken("a form's text is one form");
		// NOLINTNEXTLINE(bugprone-empty-catch): refusing it is the rule
	} catch(const affresco::DocumentError&) {
		return;
	}
	if(count != 1) return;
	affresco::lisp::Interpreter interpreter(lowLimits());
	const std::size_t before = interpreter.definitionNames().size();
	bool reached = false;
	interpreter.definePrimitive("reach", {.capability = "control", .pure = false, .call = [&](auto&, auto) {
		                                      reached = true;
		                                      return affresco::lisp::Value();
	                                      }});
	interpreter.setGate([](const affresco::lisp::CallContext& call) {
		if(call.capability == "control") throw affresco::lisp::Refusal("no");
	});
	try {
		static_cast<void>(interpreter.print(interpreter.evaluate(text, "fuzz", "agent")));
		// NOLINTNEXTLINE(bugprone-empty-catch): refusing it is the rule
	} catch(const affresco::DocumentError&) {
	}
	if(reached) affresco::fuzz::broken("the gate holds for what is evaluated");
	if(interpreter.definitionNames().size() != before) affresco::fuzz::broken("what is evaluated defines nothing");
}

} // namespace

/// @brief libFuzzer's entry point: builds the input as Lisp and holds its reader, compiler and templates to each other.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	const std::string_view text = affresco::fuzz::text(data, size);
	formsHold(text);
	const std::optional<json> tree = built(text);
	if(tree != built(text)) affresco::fuzz::broken("the same text builds to the same tree");
	agreesWithTheNotation(text, tree);
	recordingBuildsAlike(text, tree);
	buildsInPartAlike(text);
	entriesKeepTheText(text);
	keywordEditKeepsTheRest(text);
	documentsBuildAlike(text);
	includesStayOut(text);
	heldToItsAuthority(text);
	affresco::lisp::Interpreter interpreter(lowLimits());
	try {
		const affresco::lisp::Value value = interpreter.eval(text, "fuzz", "fuzz");
		static_cast<void>(interpreter.print(value));
		static_cast<void>(interpreter.toTree(value));
	} catch(const affresco::lisp::LispError& error) { // refusing it is the rule
		if(error.message().size() > maxMessage) affresco::fuzz::broken("an error quotes only the start of the text");
	}
	return 0;
}
