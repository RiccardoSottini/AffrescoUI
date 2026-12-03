/// @file
/// @brief A feature's code that builds its parts deeply: the steps it writes as data are checked at every depth, so
/// nesting can't carry a step past the check that keeps a feature's code from the person's authority.

#include "FeatureApp.hpp"

#include "Composition.hpp"

#include <doctest/doctest.h>

#include <string>

using featureapp::app;
using featureapp::json;
using featureapp::record;
using featureapp::wordCount;

namespace {

/// @brief The problems composing the app with the word count gives, one definition added.
/// @param address The definition's address.
/// @param text Its text.
/// @return Each problem, joined by newlines.
std::string problemsWith(const std::string& address, const std::string& text) {
	json definitions = wordCount();
	definitions[address] = text;
	json document = app();
	document["features"]["wordCount"] = record(definitions);
	const affresco::format::Composition composed = affresco::format::compose(document);
	std::string found;
	for(const std::string& problem : composed.problems) found += problem + "\n";
	return found;
}

/// @brief A part whose action nests a step inside `levels` conditions, each built by the feature's own function.
/// @param step The innermost step, as Lisp data.
/// @param levels How many conditions hold it.
/// @return The definitions to add: the function and the part, by address.
json deepPart(const std::string& step, int levels) {
	return {{"wordCount-deep", R"((defn wordCount-deep "Nests a step." [n] (if (= n 0) [)" + step +
	                               R"(] [{:if true :then (wordCount-deep (dec n))}])))"},
	        {"part.wordCount-p",
	         "(defpart wordCount-p :actions {:wordCount.y ~(wordCount-deep " + std::to_string(levels) + ")})"}};
}

} // namespace

TEST_CASE("features depth attack: a step its code nests deeply is refused, or the build is") {
	for(const int levels : {1, 100, 200, 300}) { // 300: deeper than any check walks (maxNesting)
		CAPTURE(levels);
		const json part = deepPart(R"({:toggle "state.other"})", levels);
		json definitions = wordCount();
		std::string found;
		{
			definitions.update(part);
			json document = app();
			document["features"]["wordCount"] = record(definitions);
			const affresco::format::Composition composed = affresco::format::compose(document);
			for(const std::string& problem : composed.problems) found += problem + "\n";
		}
		MESSAGE(found.substr(0, 400));
		CHECK_FALSE(found.empty());
	}
	CHECK(problemsWith("wordCount-x", R"((defn wordCount-x "X." [] nil))").empty());
}
