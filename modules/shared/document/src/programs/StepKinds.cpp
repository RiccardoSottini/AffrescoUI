/// @file
/// What a step needs of whoever reaches it, by its name (StepKinds.hpp).

#include "StepKinds.hpp"
#include "StepWords.hpp"

#include <algorithm>
#include <array>

namespace affresco::format {

namespace {

/// The steps any author's code may run: what a revision may add to a handler by itself. The record steps are
/// among them as a revision that adds code using one is always reviewed by the person (DataRules.cpp). What isn't here
/// is a control step, so a step added later is refused until someone says otherwise.
constexpr auto freeSteps = std::to_array<std::string_view>(
    {"set",    "push",   "remove", "toggle",   "increment",  "if",          "forEach", "while", "run",      "stop",
	 "note",   "log",    "focus",  "scrollTo", "navigate",   "edit",        "press",   "after", "debounce", "animate",
	 "copy",   "emit",   "cancel", "camera",   "openWindow", "closeWindow", "lisp",    "audio", "dismiss",  "transform",
	 "insert", "update", "delete", "undoData", "redoData",   "runHooks",    "form"});

/// The steps that decide on changes: only ever from the person's own input.
constexpr auto reviewSteps =
    std::to_array<std::string_view>({"accept", "reject", "preview", "endPreview", "restore", "revert", "undo",
	                                 "evaluate", "allowRun", "denyRun", "undoRun"});

/// The prefix of the author a feature's definitions run as.
constexpr std::string_view featurePrefix = "feature:";

/// The steps a feature's code may run that reach nothing but what it is given: the others write its state, or
/// run its own commands and the actions the app hands it.
constexpr auto featureFlow =
    std::to_array<std::string_view>({"if", "forEach", "while", "stop", "note", "log", "copy", "after", "debounce"});

/// The steps that write state, whose path must be written out under `state.<feature>`.
constexpr auto featureWrites = std::to_array<std::string_view>({"set", "toggle", "push", "remove", "increment"});

/// Tells whether a list of names holds one.
/// @param names The names.
/// @param name The name.
/// @return Whether it does.
template <std::size_t Size> bool among(const std::array<std::string_view, Size>& names, std::string_view name) {
	return std::ranges::find(names, name) != names.end();
}

/// Tells whether a path is written out, and is the feature's state or under it.
/// @param value The step's path.
/// @param feature The feature.
/// @return Whether it is.
bool ownState(const json& value, const std::string& feature) {
	if(!value.is_string()) return false;
	const std::string& path = value.get_ref<const std::string&>();
	const std::string root = "state." + feature;
	if(path.contains("{{") || !path.starts_with(root)) return false;
	return path.size() == root.size() || path[root.size()] == '.' || path[root.size()] == '[';
}

/// Tells whether a name is written out and starts with a prefix.
/// @param value The step's name.
/// @param prefix The prefix.
/// @return Whether it does.
bool namedUnder(const json& value, const std::string& prefix) {
	if(!value.is_string()) return false;
	const std::string& name = value.get_ref<const std::string&>();
	return !name.contains("{{") && name.size() > prefix.size() && name.starts_with(prefix);
}

} // namespace

bool judgedByUse(std::string_view step, std::string_view name) {
	if(name.empty() || name.contains("{{")) return false;
	if(step == "invoke" || step == "request" || step == "subscribe") return true;
	return step == "image" && name != "open" && name != "save";
}

StepKind stepKind(std::string_view name) {
	if(std::ranges::find(reviewSteps, name) != reviewSteps.end()) return StepKind::Review;
	if(std::ranges::find(freeSteps, name) != freeSteps.end()) return StepKind::Free;
	return stepNamed(name) ? StepKind::Control : StepKind::None;
}

std::string_view stepOfWord(std::string_view word) noexcept {
	if(word == "remove-state") return "remove";
	if(word == "update-record") return "update";
	if(word == "run-hooks") return "runHooks";
	if(word == "portal-close") return "portal";
	return word;
}

bool isPersonsAuthor(std::string_view author) noexcept {
	return author == "file" || author == "user" || author.starts_with("user/");
}

std::string featureAuthor(std::string_view feature) { return std::string(featurePrefix) + std::string(feature); }

bool featureMayRun(const std::string& key, const json& value, const std::string& feature) {
	if(among(featureFlow, key)) return true;
	if(among(featureWrites, key)) return ownState(value, feature);
	if(key == "run") return namedUnder(value, feature + ".") || namedUnder(value, "app.");
	// A callback of its own (after, debounce): one of its definitions
	if(key == "lisp") return namedUnder(value, feature + ".") || namedUnder(value, feature + "-");
	return false;
}

std::string_view featureOfAuthor(std::string_view author) noexcept {
	if(!author.starts_with(featurePrefix)) return {};
	author.remove_prefix(featurePrefix.size());
	return author.contains('/') ? std::string_view() : author;
}

} // namespace affresco::format
