/// @file
/// @brief Features that hold Lisp (FeaturePrograms.hpp): their names, their build, what their code reaches, and their
/// hooks and advice.

#include "FeaturePrograms.hpp"
#include "FeatureWords.hpp"
#include "FeatureManifest.hpp"
#include "Limits.hpp"
#include "Programs.hpp"

#include <affresco/lisp/Interpreter.hpp>
#include <affresco/lisp/Program.hpp>

#include <algorithm>
#include <array>
#include <format>

namespace affresco::format {

namespace {

using featurecode::among;
using featurecode::headWord;
using featurecode::ownName;
using featurecode::programPlace;

/// @brief Longest word after a feature's prefix in a definition's address.
constexpr std::size_t maxWordLength = 64;

/// @brief The definitions whose address is `<feature>-<word>`.
constexpr auto dashedForms = std::to_array<std::string_view>(
    {"defview", "defn", "def", "defmacro", "defstyle", "defcomponent", "defpart", "defcustom", "defhook"});

/// @brief The definitions whose address is written as the form wants: a key's chord, an extension's targets.
constexpr auto writtenForms = std::to_array<std::string_view>({"defkey", "add-hook", "remove-hook", "advice"});

/// @brief The definitions a feature can't hold, and why.
constexpr auto refusedForms = std::to_array<std::pair<std::string_view, std::string_view>>(
    {{"defscreen", "a feature has no window: it adds to the app's"},
	 {"defdefaults", "a feature's members are its own, never defaults for the app"},
	 {"defmenu", "a feature adds menu items with a defpart's :menus, never a menu of its own"},
	 {"deftokens", "a feature has no tokens of its own: it uses the app's"},
	 {"include", "a feature's files are all in its record"},
	 {"ns", "a feature's names are written in full, with its prefix"}});

/// @brief Tells whether a text is a word after a feature's prefix: letters, digits, '_', '-' and '.', starting with a
/// letter or '_'.
/// @param word The text.
/// @return true if it is one, and at most maxWordLength long.
bool featureWord(std::string_view word) {
	const auto part = [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
		       c == '.';
	};
	return !word.empty() && word.size() <= maxWordLength && part(word.front()) && word.front() != '-' &&
	       word.front() != '.' && std::ranges::all_of(word, part);
}

/// @brief Tells whether a name is inside a feature's namespace: `<feature><separator><word>`.
/// @param name The name.
/// @param feature The feature.
/// @param separator '.' or '-'.
/// @return true if it is.
bool namespaced(std::string_view name, std::string_view feature, char separator) {
	return name.size() > feature.size() + 1 && name.starts_with(feature) && name[feature.size()] == separator &&
	       featureWord(name.substr(feature.size() + 1));
}

/// @brief The sections each definition form builds by itself: a defpart's are those it names.
/// @param kind The form.
/// @return The section, or "".
std::string_view sectionOfKind(std::string_view kind) {
	constexpr auto sections =
	    std::to_array<std::pair<std::string_view, std::string_view>>({{"defstate", "state"},
		                                                              {"defcomputed", "computed"},
		                                                              {"defcommand", "actions"},
		                                                              {"defkey", "keys"},
		                                                              {"defcustom", "settings"},
		                                                              {"defstyle", "styles"},
		                                                              {"defcomponent", "components"}});
	for(const auto& [form, section] : sections)
		if(form == kind) return section;
	return {};
}

/// @brief Why a feature can't hold a form, if it can't.
/// @param kind The form.
/// @return The reason, or "" if it may.
std::string_view refusalOf(std::string_view kind) {
	for(const auto& [form, why] : refusedForms)
		if(form == kind) return why;
	return {};
}

/// @brief A definition's name, from its address: a section's definitions are kept under "<section>.<name>", a
/// defpart's under "part.<name>" (lisp's addresses), the others under their names.
/// @param kind The definition's form.
/// @param address Its address.
/// @return The name.
std::string_view nameAt(std::string_view kind, std::string_view address) {
	std::size_t prefix = 0;
	if(const std::string_view section = sectionOfKind(kind);
	   !section.empty() && kind != "defcommand" && kind != "defkey" && kind != "defcustom")
		prefix = section.size() + 1;
	else if(kind == "defpart") prefix = std::string_view("part.").size();
	address.remove_prefix(std::min(address.size(), prefix));
	return address;
}

/// @brief The problem with a command's name, if any.
/// @param feature The feature.
/// @param name The name.
/// @return What is wrong, or "".
std::string commandNameProblem(const std::string& feature, std::string_view name) {
	if(!namespaced(name, feature, '.')) return std::format("a command's name must start with '{}.'", feature);
	return name.substr(feature.size() + 1).starts_with("adapted.") ? "\"adapted.\" names are the adapter's" : "";
}

/// @brief The problem with one definition's address, if any.
/// @param feature The feature.
/// @param kind The definition's form.
/// @param address Its address.
/// @return What is wrong, or "".
std::string addressProblem(const std::string& feature, std::string_view kind, std::string_view address) {
	const std::string_view name = nameAt(kind, address);
	if(const std::string_view refused = refusalOf(kind); !refused.empty())
		return std::format("a feature can't hold a {}: {}", kind, refused);
	if(kind == "defstate" || kind == "defcomputed")
		return name == feature ? "" : std::format("a {} of a feature is named '{}'", kind, feature);
	if(kind == "defcommand") return commandNameProblem(feature, name);
	if(among(dashedForms, kind))
		return namespaced(name, feature, '-') ? "" : std::format("a {}'s name must start with '{}-'", kind, feature);
	if(among(writtenForms, kind)) return "";
	return std::format("a feature can't hold a {}", kind);
}

/// @brief A build's error as a problem, at the definition it names.
/// @param feature The feature.
/// @param error The error.
/// @return "features.<feature>.provides.program.<file>.<definition>: ... (line L, column C)".
std::string buildProblem(const std::string& feature, const lisp::LispError& error) {
	std::string place = programPlace(feature);
	if(!error.file().empty()) place.append(".").append(error.file());
	if(!error.definition().empty()) place.append(".").append(error.definition());
	const std::string at =
	    error.line() == 0 ? std::string() : std::format(" (line {}, column {})", error.line(), error.column());
	return error.exhausted() ? std::format("{}: its build ran out of its budget: {}{}", place, error.message(), at)
	                         : std::format("{}: {}{}", place, error.message(), at);
}

/// @brief The definitions of a feature's program, read without building it.
/// @param feature The feature.
/// @param section Its program.
/// @param problems Receives why it can't be read.
/// @return Its entries; none if it can't be read.
std::vector<lisp::Entry> entriesOf(const std::string& feature, const json& section,
                                   std::vector<std::string>& problems) {
	try {
		std::vector<lisp::Entry> entries = lisp::programOf(section).entries();
		for(lisp::Entry& entry : entries)
			if(entry.kind.empty()) entry.kind = headWord(entry.text);
		return entries;
	} catch(const DocumentError& error) {
		problems.push_back(std::format("{}: {}", programPlace(feature), plainMessage(error)));
		return {};
	}
}

/// @brief The definitions that may have built a section, for a problem to name: those whose form builds it, and the
/// defparts that name it (or every defpart, when none does by its text).
/// @param entries The feature's definitions.
/// @param section The section.
/// @return Their addresses, "a, b".
std::string buildersOf(const std::vector<lisp::Entry>& entries, std::string_view section) {
	std::vector<std::string_view> found;
	const std::string keyword = std::format(":{}", section);
	for(const lisp::Entry& entry : entries)
		if(sectionOfKind(entry.kind) == section || (entry.kind == "defstate" && section == "stateTypes") ||
		   (entry.kind == "defpart" && entry.text.contains(keyword)))
			found.emplace_back(entry.name);
	if(found.empty())
		for(const lisp::Entry& entry : entries)
			if(entry.kind == "defpart") found.emplace_back(entry.name);
	std::string text;
	for(const std::string_view name : found) text.append(text.empty() ? "" : ", ").append(name);
	return text.empty() ? std::string("the program") : text;
}

/// @brief A copy of a feature's built views without the ids a view's node repeats from its key, so that they check
/// as a JSON feature's views do.
/// @param views The built views.
/// @return Them, each node without an "id" equal to its key.
json viewsWithoutIds(const json& views) {
	json result = views;
	for(auto& [point, nodes] : result.items())
		if(nodes.is_object())
			for(auto& [id, node] : nodes.items())
				if(node.is_object() && node.value("id", json()) == json(id)) node.erase("id");
	return result;
}

/// @brief Menus as composition merges them, `{ "<menu>": { "<item>": {...} } }`: a menu's "items" read as its items.
/// @param menus The built menus (an object).
/// @return Them.
json flatMenus(const json& menus) {
	json result = json::object();
	for(const auto& [menu, items] : menus.items())
		result[menu] = items.is_object() && items.contains("items") ? items["items"] : items;
	return result;
}

/// @brief Checks a built menu's items: each an object named in the feature's namespace.
/// @param feature The feature.
/// @param items The menu's items.
/// @param at The menu's place.
/// @param problems Receives each item outside.
void checkMenuItems(const std::string& feature, const json& items, const std::string& at,
                    std::vector<std::string>& problems) {
	if(!items.is_object()) {
		problems.push_back(at + ": expected an object of items");
		return;
	}
	for(const auto& [item, entry] : items.items())
		if(!ownName(item, feature) || !entry.is_object())
			problems.push_back(std::format("{}.{}: an item must be an object named '{}.<word>'", at, item, feature));
}

/// @brief Checks one built section's members: each inside the feature's namespace, in the shape a feature gives.
/// @param feature The feature.
/// @param section The section's name.
/// @param members The section (an object).
/// @param place The section's place.
/// @param problems Receives each member outside.
void checkMembers(const std::string& feature, const std::string& section, const json& members, const std::string& place,
                  std::vector<std::string>& problems) {
	for(const auto& [member, value] : members.items()) {
		const std::string at = std::format("{}.{}", place, member);
		if(section == "state" || section == "computed") {
			if(member != feature) problems.push_back(std::format("{}: a feature's {} is '{}'", at, section, feature));
		} else if(section == "actions" || section == "exports") {
			if(!namespaced(member, feature, '.'))
				problems.push_back(std::format("{}: the name must start with '{}.'", at, feature));
		} else if(section == "menus") {
			checkMenuItems(feature, value, at, problems);
		} else if(section != "keys" && section != "views" && !ownName(member, feature)) {
			problems.push_back(std::format("{}: the name must start with '{}-' or '{}.'", at, feature, feature));
		}
	}
}

/// @brief Adds the steps written as data in what a feature's program built that its code couldn't run: the app runs
/// them later, from a key, a menu or a view, with no feature's authority to check them then.
/// @param feature The feature.
/// @param value A part, or a value inside it.
/// @param place Its place.
/// @param problems Receives each step.
/// @param depth How deep it is.
void checkDataSteps(const std::string& feature, const json& value, const std::string& place,
                    std::vector<std::string>& problems, int depth) {
	if(depth > maxNesting) { // the steps deeper still would go unchecked: refused, not passed
		problems.push_back(std::format("{}: nested more than {} levels", place, maxNesting));
		return;
	}
	if(value.is_object()) {
		for(const auto& [key, item] : value.items())
			if(stepKind(key) != StepKind::None && !featureMayRun(key, item, feature))
				problems.push_back(std::format("{}: a feature's code may not run the step '{}' so: it writes only its "
				                               "own state and runs its own commands and what the app hands it",
				                               place, key));
		for(const auto& [key, item] : value.items())
			if(item.is_structured()) checkDataSteps(feature, item, std::format("{}.{}", place, key), problems, depth + 1);
	} else if(value.is_array()) {
		for(std::size_t index = 0; index < value.size(); ++index)
			if(value[index].is_structured())
				checkDataSteps(feature, value[index], std::format("{}[{}]", place, index), problems, depth + 1);
	}
}

/// @brief Joins the sections a feature's program built to its parts: only the parts a feature provides, as objects,
/// each member in its namespace.
/// @param feature The feature.
/// @param place The program's place, for problems.
/// @param built The feature being built.
void joinBuiltSections(const std::string& feature, const std::string& place, BuiltFeature& built) {
	for(const auto& [section, members] : built.program->tree.items()) {
		if(section == "format" || section == "version") continue;
		const std::string at =
		    std::format("{}.{}", place, built.entries.empty() ? "" : buildersOf(built.entries, section));
		if(!among(featureParts, section)) {
			built.problems.push_back(std::format("{}: builds '{}', which a feature can't give", at, section));
			continue;
		}
		if(!members.is_object()) {
			built.problems.push_back(std::format("{}: builds '{}' as something other than an object", at, section));
			continue;
		}
		checkMembers(feature, section, members, std::format("{} (built: {})", at, section), built.problems);
		built.parts[section] = section == "views"   ? viewsWithoutIds(members)
		                       : section == "menus" ? flatMenus(members)
		                                            : members;
	}
}

/// @brief Checks what a feature's program built: only the parts a feature provides, each member in its namespace, its
/// views and exports as a JSON feature's, and no control step.
/// @param feature The feature.
/// @param built The feature being built: its tree's sections join its parts.
void checkBuiltTree(const std::string& feature, BuiltFeature& built) {
	const std::string place = programPlace(feature);
	joinBuiltSections(feature, place, built);
	try {
		if(built.parts.contains("views")) checkProvidedViews(built.parts["views"], feature, place + ".views");
		if(built.parts.contains("exports")) checkExportsSection(built.parts["exports"], place + ".exports");
	} catch(const DocumentError& error) {
		built.problems.push_back(plainMessage(error));
	}
	for(const std::string& step : controlStepsIn(built.parts, place))
		built.problems.push_back(step + " is a control step: a feature that uses one is installed by the host");
	for(const auto& [section, part] : built.parts.items())
		if(section != "state" && section != "settings" && section != "styles" && section != "exports")
			checkDataSteps(feature, part, std::format("{}.{}", place, section), built.problems, 1);
}

/// @brief Adds the problems with the addresses of a feature's definitions.
/// @param feature The feature.
/// @param entries Its definitions.
/// @param problems Receives each, with the definition's place.
void addNameProblems(const std::string& feature, const std::vector<lisp::Entry>& entries,
                     std::vector<std::string>& problems) {
	for(const lisp::Entry& entry : entries)
		if(const std::string why = addressProblem(feature, entry.kind, entry.name); !why.empty())
			problems.push_back(std::format("{}.{}.{}: {}", programPlace(feature), entry.file, entry.name, why));
}

} // namespace

namespace featurecode {

bool ownName(std::string_view name, std::string_view feature) {
	return namespaced(name, feature, '.') || namespaced(name, feature, '-');
}

std::string programPlace(const std::string& feature) { return std::format("features.{}.provides.program", feature); }

bool endsWord(char c) { return std::string_view(" \t\r\n()[]{}\"';`~@,^").contains(c); }

std::string headWord(std::string_view text) {
	std::size_t at = 0;
	while(at < text.size()) {
		if(text[at] == ';') at = std::min(text.size(), text.find('\n', at));
		else if(text[at] == ' ' || text[at] == '\t' || text[at] == '\r' || text[at] == '\n' || text[at] == ',') ++at;
		else break;
	}
	if(at >= text.size() || text[at] != '(') return {};
	const std::size_t start = ++at;
	while(at < text.size() && !endsWord(text[at])) ++at;
	return std::string(text.substr(start, at - start));
}

} // namespace featurecode

std::vector<std::string> programNameProblems(const std::string& feature, const json& section) {
	std::vector<std::string> problems;
	addNameProblems(feature, entriesOf(feature, section, problems), problems);
	return problems;
}

BuiltFeature builtFeature(const std::string& feature, const json& provides) {
	BuiltFeature built;
	const json& section = provides.at("program");
	built.entries = entriesOf(feature, section, built.problems);
	addNameProblems(feature, built.entries, built.problems);
	if(!built.problems.empty()) return built;
	lisp::keepFeatureBuilds(); // the app's own section stays kept beside each feature's
	try {
		built.program = lisp::builtProgram(section);
	} catch(const lisp::LispError& error) {
		built.problems.push_back(buildProblem(feature, error));
		return built;
	} catch(const DocumentError& error) {
		built.problems.push_back(std::format("{}: {}", programPlace(feature), plainMessage(error)));
		return built;
	}
	checkBuiltTree(feature, built);
	if(!built.problems.empty()) built.parts = json::object();
	return built;
}

} // namespace affresco::format
