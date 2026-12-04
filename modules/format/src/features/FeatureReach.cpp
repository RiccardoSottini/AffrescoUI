/// @file
/// @brief What a feature's code reaches (FeaturePrograms.hpp, programReachProblems()): the steps it runs, the paths
/// it writes and reads, and the names it uses.

#include "ExpressionFunctions.hpp"
#include "FeaturePrograms.hpp"
#include "FeatureWords.hpp"
#include "Programs.hpp"

#include <affresco/lisp/Program.hpp>

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::format {

namespace {

using featurecode::among;
using featurecode::endsWord;
using featurecode::ownName;
using featurecode::programPlace;

/// @brief The steps a feature's code may run.
constexpr auto featureSteps = std::to_array<std::string_view>(
    {"set", "toggle", "push", "remove-state", "after", "debounce", "run", "copy", "log"});

/// @brief The steps among them that write state, whose path must be written out under `state.<feature>`.
constexpr auto writingSteps = std::to_array<std::string_view>({"set", "toggle", "push", "remove-state"});

/// @brief The definitions whose code runs in the app: their bodies read only what they are given and the feature's own.
constexpr auto functionForms = std::to_array<std::string_view>({"defn", "defcommand"});

/// @brief The roots of the app's values a definition may read by name.
constexpr auto valueRoots = std::to_array<std::string_view>({"app.", "state.", "computed.", "settings."});

/// @brief The steps the language says itself, which a program can't name as steps (Programs::defineSteps()).
constexpr auto unspokenSteps = std::to_array<std::string_view>({"if", "forEach", "while", "stop", "note", "lisp"});

/// @brief The app's bare values a running program reads by name (Programs' app variables): the app's, never a
/// feature's.
constexpr auto appVariables = std::to_array<std::string_view>(
    {"window",       "revision", "proposals",   "history",  "preview",     "mode",  "theme",
	 "locale",       "screen",   "context",     "commands", "keybindings", "menus", "settings",
	 "settingsList", "services", "connections", "auth",     "requests",    "peers", "windows"});

/// @brief Tells whether a word of a program is a step when it runs: every step is a primitive of its word, but those
/// the language says itself, and `remove` and `update`, which are the language's (their steps are `remove-state`
/// and `update-record`).
/// @param word The word.
/// @return true if it is.
bool stepWord(std::string_view word) {
	if(word == "remove" || word == "update") return false;
	const std::string_view step = stepOfWord(word);
	return !among(unspokenSteps, step) && stepKind(step) != StepKind::None;
}

/// @brief The app's paths a definition's text names as words (`state.other.x`, `app.editor.text`): outside its
/// strings and comments, each word starting with one of the roots.
/// @param text The text.
/// @param roots The roots ("app.", ...).
/// @return Them, in order, each once.
std::vector<std::string> pathsWritten(std::string_view text, std::span<const std::string_view> roots) {
	std::vector<std::string> found;
	for(std::size_t at = 0; at < text.size();) {
		const char c = text[at];
		if(c == ';') {
			at = std::min(text.size(), text.find('\n', at));
		} else if(c == '"') {
			for(++at; at < text.size() && text[at] != '"'; ++at)
				if(text[at] == '\\') ++at;
			++at;
		} else if(endsWord(c)) {
			++at;
		} else {
			const std::size_t start = at;
			while(at < text.size() && !endsWord(text[at])) ++at;
			const std::string_view word = text.substr(start, at - start);
			if(std::ranges::any_of(roots, [&](std::string_view root) { return word.starts_with(root); }) &&
			   std::ranges::find(found, word) == found.end())
				found.emplace_back(word);
		}
	}
	return found;
}

/// @brief Tells whether a path of the app is the feature's own: `state.<feature>`, `computed.<feature>` or
/// `settings.<feature>-...`/`settings.<feature>.<...>`, or below one.
/// @param path The path ("state.wordCount.characters").
/// @param feature The feature.
/// @return true if it is.
bool ownPath(std::string_view path, std::string_view feature) {
	for(const std::string_view root : {std::string_view("state."), std::string_view("computed.")})
		if(path.starts_with(root)) {
			const std::string_view rest = path.substr(root.size());
			return rest.starts_with(feature) &&
			       (rest.size() == feature.size() || rest[feature.size()] == '.' || rest[feature.size()] == '[');
		}
	if(path.starts_with("settings.")) return ownName(path.substr(9), feature);
	return false;
}

/// @brief Tells whether a word is an argument of a `#(...)` function: `%`, `%&` or `%1` to `%9`.
/// @param word The word.
/// @return Whether it is.
bool lambdaArgument(std::string_view word) {
	return word == "%" || word == "%&" || (word.size() == 2 && word[1] >= '1' && word[1] <= '9');
}

/// @brief What a feature's code may reach, for one definition.
struct Reach {
	const std::string& feature;                         ///< The feature.
	const BuiltFeature& built;                          ///< What its program built.
	const json& needs;                                  ///< Its needs.
	const std::set<std::string, std::less<>>& defined;  ///< Its definitions' addresses.
	const std::set<std::string, std::less<>>& commands; ///< Its commands.
	std::vector<std::string>& problems;                 ///< Receives each problem.

	/// @brief Adds a problem of a definition.
	/// @param entry The definition.
	/// @param message What is wrong.
	void problem(const lisp::Entry& entry, const std::string& message) const {
		problems.push_back(std::format("{}.{}.{}: {}", programPlace(feature), entry.file, entry.name, message));
	}

	/// @brief The texts a definition calls a name with, written out, if it calls it no other way.
	/// @param entry The definition.
	/// @param word The name.
	/// @return Them, or nullptr if it calls it with a computed text or uses it as a value.
	const std::vector<std::string>* writtenTexts(const lisp::Entry& entry, const std::string& word) const {
		const auto calls = built.program->namedCalls.find(entry.name);
		if(calls == built.program->namedCalls.end() || calls->second.otherwise.contains(word)) return nullptr;
		const auto texts = calls->second.texts.find(word);
		return texts == calls->second.texts.end() ? nullptr : &texts->second;
	}

	/// @brief Checks a step a definition uses.
	/// @param entry The definition.
	/// @param word The step's word.
	void checkStep(const lisp::Entry& entry, const std::string& word) const {
		if(!among(featureSteps, word)) {
			problem(entry, std::format("uses the step '{}', which a feature's code can't run (a feature that needs it "
			                           "is installed by the host)",
			                           word));
			return;
		}
		const bool writes = among(writingSteps, word);
		if(!writes && word != "run") return;
		const std::vector<std::string>* texts = writtenTexts(entry, word);
		if(!texts) {
			problem(entry, std::format("'{}' must name {} written out", word,
			                           writes ? std::format("its path, \"state.{}...\",", feature) : "what it runs"));
			return;
		}
		for(const std::string& text : *texts)
			if(writes && !(text.starts_with("state.") && ownPath(text, feature)))
				problem(entry, std::format(R"('{}' writes "{}": a feature writes only under "state.{}")", word, text,
				                           feature));
			else if(!writes && !runnable(text))
				problem(entry,
				        std::format(R"(runs "{}": a feature runs only its own commands and the actions it needs )"
				                    R"(("app.<need>" of kind action))",
				                    text));
	}

	/// @brief Tells whether a feature may run something by name.
	/// @param text The name: one of its commands, or `app.<need>`.
	/// @return true if it may.
	[[nodiscard]] bool runnable(std::string_view text) const {
		if(commands.contains(text)) return true;
		if(!text.starts_with("app.")) return false;
		const auto need = needs.find(std::string(text.substr(4)));
		return need != needs.end() && need->is_object() && need->value("kind", "") == "action";
	}

	/// @brief Checks one name a definition uses, not a path: a step, an app variable, or something undefined.
	/// @param entry The definition.
	/// @param word The name.
	/// @param function Whether the definition is a function.
	/// @param undefined What it uses that nothing defines.
	void checkName(const lisp::Entry& entry, const std::string& word, bool function,
	               const std::set<std::string, std::less<>>& undefined) const {
		if(stepWord(word)) checkStep(entry, word);
		else if(function && among(appVariables, word))
			problem(entry, std::format("reads '{}': pass it to the function as an argument from the view", word));
		else if(undefined.contains(word) && !detail::findFunction(word) && !among(appVariables, word))
			problem(entry,
			        std::format("uses '{}', which the feature doesn't define and the language doesn't have", word));
	}

	/// @brief Checks the names a definition's text writes that the language keeps for what it compiles (`%read`, which
	/// a path compiles to, reads any path), and the function that would make one (`symbol`).
	/// @param entry The definition.
	/// @param names The names its code uses.
	void checkKeptNames(const lisp::Entry& entry, const std::vector<std::string>& names) const {
		constexpr std::array<std::string_view, 1> percent = {"%"};
		for(const std::string& word : pathsWritten(entry.text, percent))
			if(!lambdaArgument(word))
				problem(entry, std::format("uses '{}', a name the language keeps for what it compiles", word));
		if(std::ranges::find(names, "symbol") != names.end())
			problem(entry, "uses 'symbol': a feature's code writes out the names it uses");
	}

	/// @brief Checks what one definition uses.
	/// @param entry The definition.
	/// @param names The names its code uses.
	/// @param undefined What it uses that nothing defines.
	void check(const lisp::Entry& entry, const std::vector<std::string>& names,
	           const std::set<std::string, std::less<>>& undefined) const {
		const bool function = among(functionForms, entry.kind);
		// The paths a function reads: the words of its text (the build reads them as the app's, and doesn't list
		// them), and those its macros give
		std::vector<std::string> paths = function ? pathsWritten(entry.text, valueRoots) : std::vector<std::string>();
		checkKeptNames(entry, names);
		for(const std::string& word : names) {
			if(defined.contains(word) || word.starts_with('%')) continue;
			if(std::ranges::any_of(valueRoots, [&](std::string_view root) { return word.starts_with(root); })) {
				if(function && std::ranges::find(paths, word) == paths.end()) paths.push_back(word);
				continue;
			}
			checkName(entry, word, function, undefined);
		}
		for(const std::string& path : paths)
			if(!ownPath(path, feature))
				problem(entry, std::format("reads '{}': pass it to the function as an argument from the view", path));
	}
};

} // namespace

std::vector<std::string> programReachProblems(const std::string& feature, const BuiltFeature& built,
                                              const json& needs) {
	std::vector<std::string> problems;
	if(!built.program) return problems;
	std::set<std::string, std::less<>> defined, commands;
	for(const lisp::Entry& entry : built.entries) {
		defined.insert(entry.name);
		if(entry.kind == "defcommand") commands.insert(entry.name);
	}
	std::map<std::string, std::set<std::string, std::less<>>, std::less<>> undefined;
	for(const lisp::UndefinedName& use : built.program->undefined) undefined[use.definition].insert(use.name);
	const json noNeeds = json::object();
	const Reach reach{feature, built, needs.is_object() ? needs : noNeeds, defined, commands, problems};
	const std::set<std::string, std::less<>> none;
	const std::vector<std::string> nothing;
	for(const lisp::Entry& entry : built.entries) {
		const auto used = built.program->namesUsed.find(entry.name);
		const auto names = undefined.find(entry.name);
		reach.check(entry, used == built.program->namesUsed.end() ? nothing : used->second,
		            names == undefined.end() ? none : names->second);
	}
	return problems;
}

} // namespace affresco::format
