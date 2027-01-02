/// @file
/// format::Programs: what a feature's code may reach as it runs, the second line after composition's
/// (FeaturePrograms.hpp), and the actions the app hands it.

#include "Programs.hpp"

#include "ComposedVersions.hpp"
#include "Engine.hpp"

#include <affresco/core/FeatureOrigin.hpp>
#include <affresco/lisp/Document.hpp>

#include <algorithm>
#include <array>
#include <format>

namespace affresco::format {

namespace {

/// The definition a step's place names, as Programs::runStepPrimitive() writes it ("lisp <definition>.<step>").
/// @param where The place.
/// @return The definition; the place itself when it names none.
std::string definitionAt(const std::string& where) {
	constexpr std::string_view lisp = "lisp ";
	if(!where.starts_with(lisp)) return where;
	const std::string rest = where.substr(lisp.size());
	const std::size_t dot = rest.rfind('.');
	return dot == std::string::npos ? rest : rest.substr(0, dot);
}

} // namespace

// Only what the history says the file shipped stays the file's, and only for a feature never installed: an install's
// record names where it came from, and version control confines one that ever did (Repository::creditFeatures())
void creditFeatures(const json& source, const json& section, json& authors) {
	for(const auto& [file, entries] : section.items()) {
		const std::string feature = lisp::featureOfFile(file);
		if(feature.empty() || !entries.is_object()) continue;
		json& ofFile = authors[file];
		const bool shipped = !installedFeature(source, feature);
		for(const auto& [name, text] : entries.items())
			if(!shipped || !ofFile.is_object() || ofFile.value(name, json()) != "file")
				ofFile[name] = featureAuthor(feature);
	}
}

json Programs::runningProgram(const json& source) const {
	const auto* composed = dynamic_cast<const ComposedVersions*>(&engine_.versions);
	if(!composed || composed->mergedFeatures().empty()) return source.at("program");
	return lisp::effectiveProgram(source, composed->mergedFeatures());
}

std::string Programs::featureRunning() const {
	if(!engine_.authority) return {};
	for(const std::string& author : engine_.authority->authors)
		if(const std::string_view feature = featureOfAuthor(author); !feature.empty()) return std::string(feature);
	return {};
}

void Programs::checkFeatureStep(const json& step, const std::string& where) const {
	if(!engine_.authority) return;
	for(const std::string& author : engine_.authority->authors) {
		const std::string feature(featureOfAuthor(author));
		if(feature.empty()) continue;
		for(const auto& [key, value] : step.items())
			if(stepKind(key) != StepKind::None && !featureMayRun(key, value, feature))
				fail(where,
				     std::format("the feature \"{}\" led here, from {}, and a feature's code may not run the step "
				                 "\"{}\" so: it writes only its own state and runs its own commands and what the app "
				                 "hands it",
				                 feature, definitionAt(where), key));
	}
}

void Programs::checkFeatureCall(std::string_view primitive, std::span<const std::string> ran) {
	for(const std::string& author : ran)
		if(const std::string_view feature = featureOfAuthor(author); !feature.empty())
			throw lisp::Refusal(
			    "the feature \"" + std::string(feature) +
			    "\" led here, and a feature's code may not run "
			    "the step \"" +
			    std::string(primitive) +
			    "\" so: it writes only its own state and runs its own commands and what the app hands it");
}

// The app's action runs as the feature's code asked, with none of its authors' reach: a stranger's, so it runs no
// control step either
void Programs::runForFeature(const std::string& feature, const std::string& need,
                             const std::function<void(const std::string&)>& run) {
	StepAuthority apart{{featureAuthor(feature) + "/app"}, engine_.authority ? engine_.authority->run : nullptr};
	if(engine_.authority)
		for(const std::string& author : engine_.authority->authors)
			if(featureOfAuthor(author).empty() && author != apart.authors.front()) apart.authors.push_back(author);
	const AuthorityScope holder(engine_, &apart);
	std::optional<lisp::Interpreter::Apart> fresh;
	if(live_) fresh.emplace(*live_);
	run(feature + ".adapted." + need);
}

} // namespace affresco::format
