/// @file
/// @brief A feature's hooks and advice (FeaturePrograms.hpp, programExtensionProblems()): each joins only what the
/// points it is placed in offer.

#include "ContributionPoints.hpp"
#include "FeaturePrograms.hpp"
#include "FeatureWords.hpp"

#include <affresco/lisp/Program.hpp>

#include <format>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

using featurecode::headWord;
using featurecode::programPlace;

/// @brief What the points a feature is placed in offer its extensions.
struct Offered {
	std::set<std::string, std::less<>> hooks;   ///< The hook points they list, that the app declares with `defhook`.
	std::set<std::string, std::less<>> listed;  ///< The hook points they list, declared or not.
	std::set<std::string, std::less<>> actions; ///< The actions of the action exports they receive.
};

/// @brief Adds what one point offers: the hook points it lists, and the actions of the action exports it receives.
/// @param point The point.
/// @param exports The app's exports.
/// @param offered Receives them.
void addOffers(const json& point, const json& exports, Offered& offered) {
	for(const json& hook : point.value("hooks", json::array()))
		if(hook.is_string()) offered.listed.insert(hook.get<std::string>());
	for(const json& exported : point.value("receives", json::array())) {
		if(!exported.is_string() || !exports.contains(exported.get<std::string>())) continue;
		if(const json& entry = exports[exported.get<std::string>()]; exportKind(entry) == "action")
			if(std::string action = actionTarget(entry); !action.empty()) offered.actions.insert(std::move(action));
	}
}

/// @brief The hook points of a list that the app's program declares with `defhook`.
/// @param document The app's document.
/// @param listed The hook points.
/// @return Those it declares.
std::set<std::string, std::less<>> declaredHooks(const json& document,
                                                 const std::set<std::string, std::less<>>& listed) {
	std::set<std::string, std::less<>> declared;
	if(!lisp::hasProgram(document)) return declared;
	try {
		const lisp::Program program = lisp::programOf(document["program"]); // a loop over a temporary's member dangles
		for(const lisp::Entry& entry : program.entries())
			if(headWord(entry.text) == "defhook" && listed.contains(entry.name)) declared.insert(entry.name);
		// NOLINTNEXTLINE(bugprone-empty-catch): the app's own check reports it; meanwhile it declares no hook
	} catch(const DocumentError&) {
	}
	return declared;
}

/// @brief What the points a feature is placed in offer its hooks and advice.
/// @param document The app's document.
/// @param placed The points.
/// @return What they offer.
Offered offeredBy(const json& document, const std::vector<std::string>& placed) {
	Offered offered;
	const json points = document.value("points", json::object());
	const json exports = document.value("exports", json::object());
	if(!points.is_object() || !exports.is_object()) return offered;
	for(const std::string& name : placed)
		if(const auto point = points.find(name); point != points.end() && point->is_object())
			addOffers(*point, exports, offered);
	if(!offered.listed.empty()) offered.hooks = declaredHooks(document, offered.listed);
	return offered;
}

/// @brief Why an extension of a feature can't join the app, if it can't.
/// @param extension The extension.
/// @param defined The feature's definitions.
/// @param offered What its points offer.
/// @return What is wrong, or "".
std::string extensionProblem(const lisp::Extension& extension, const std::set<std::string, std::less<>>& defined,
                             const Offered& offered) {
	if(extension.targets.empty()) return "names nothing to join";
	const std::string& target = extension.targets.front();
	if(!defined.contains(extension.targets.back()))
		return std::format("its function '{}' must be one of the feature's own", extension.targets.back());
	if(extension.kind == "advice")
		return offered.actions.contains(target)
		           ? ""
				   : std::format("advises '{}': a feature advises only an action export a point it is placed in "
				                 "receives",
				                 target);
	if(offered.hooks.contains(target)) return "";
	return offered.listed.contains(target)
	           ? std::format("the app declares no hook point '{}' (defhook)", target)
			   : std::format("joins the hook '{}': no point the feature is placed in lists it (points.<name>.hooks)",
			                 target);
}

} // namespace

std::vector<std::string> programExtensionProblems(const std::string& feature, const BuiltFeature& built,
                                                  const json& document, const std::vector<std::string>& placed,
                                                  std::vector<FeatureExtension>& accepted) {
	std::vector<std::string> problems;
	if(!built.program || built.program->extensions.empty()) return problems;
	std::set<std::string, std::less<>> defined;
	std::map<std::string, std::string, std::less<>> files;
	for(const lisp::Entry& entry : built.entries) {
		defined.insert(entry.name);
		files.emplace(entry.name, entry.file);
	}
	const Offered offered = offeredBy(document, placed);
	for(const lisp::Extension& extension : built.program->extensions) {
		if(const std::string why = extensionProblem(extension, defined, offered); !why.empty()) {
			const auto file = files.find(extension.name);
			problems.push_back(std::format("{}.{}.{}: {}", programPlace(feature),
			                               file == files.end() ? std::string() : file->second, extension.name, why));
		} else accepted.push_back({feature, extension.kind, extension.name, extension.targets.front()});
	}
	return problems;
}

} // namespace affresco::format
