/// @file
/// @brief The checker's and the rules' verdicts on a fixed corpus, compared with a golden file the code before any of
/// their shortcuts wrote: every example in both notations, every screen file, seeded mutations that bring findings,
/// and seeded revisions of each, judged. A shortcut that changes one finding, message or verdict changes a line.
///
/// When a change of the checker's findings is meant (or an example changes), rewrite the file with
/// `AFFRESCOUI_CHECKER_GOLDEN=write ./build/affrescoui_unit_tests -tc="*corpus*"` and review its diff.

#include "Checker.hpp"
#include "CheckerCorpus.hpp"

#include <affresco/core/Portable.hpp>

#include <doctest/doctest.h>

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using affresco::json;
namespace corpus = affresco::test::corpus;

namespace {

/// @brief Where the golden file is.
/// @return Its path.
std::filesystem::path goldenFile() { return corpus::repository() / "tests" / "unit" / "checker_corpus.txt"; }

/// @brief Records what the checker finds in a document, and what Rules::findings() says of it.
/// @param document The document, with its state.
/// @param lines Gets the lines.
void recordFindings(const json& document, std::vector<std::string>& lines) {
	const json state = document.value("state", json::object());
	const auto found = affresco::format::check(document, state, {});
	if(!found) lines.emplace_back("check: not checked (past the checker's limits)");
	else
		for(const affresco::format::Finding& finding : *found) lines.push_back("check: " + finding.text());
	for(const std::string& line : affresco::format::Rules().findings(document, state))
		lines.push_back("rules: " + line);
}

/// @brief Records how the rules judge each revision of a document, by a fresh Rules each time.
/// @param document The corpus document.
/// @param lines Gets the lines.
void recordJudged(const corpus::Document& document, std::vector<std::string>& lines) {
	for(const corpus::Variant& revision : corpus::revisions(document)) {
		lines.push_back("-- " + revision.name);
		lines.push_back("checkChange: " + corpus::outcomeOf([&] {
			                affresco::format::Rules().checkChange(document.document, revision.document);
		                }));
		lines.push_back("checkOwnChange: " + corpus::outcomeOf([&] {
			                affresco::format::Rules().checkOwnChange(document.document, revision.document);
		                }));
		lines.push_back("validate: " +
		                corpus::outcomeOf([&] { affresco::format::Rules().validate(revision.document); }));
	}
}

/// @brief The corpus's lines.
/// @return Them, one per finding or verdict.
std::vector<std::string> corpusLines() {
	std::vector<std::string> lines;
	for(const corpus::Document& document : corpus::documents()) {
		lines.push_back("== " + document.name);
		recordFindings(document.document, lines);
		for(const corpus::Variant& mutation : corpus::mutations(document)) {
			lines.push_back("== " + document.name + " | " + mutation.name);
			recordFindings(mutation.document, lines);
		}
		lines.push_back("== " + document.name + " | judged");
		recordJudged(document, lines);
	}
	return lines;
}

} // namespace

TEST_CASE("checker corpus: the findings and verdicts on every example, screen and seeded change are as recorded") {
	const std::vector<std::string> lines = corpusLines();
	REQUIRE(lines.size() > 1000U);
	if(affresco::environmentVariable("AFFRESCOUI_CHECKER_GOLDEN") == "write") {
		std::ofstream out(goldenFile(), std::ios::binary);
		for(const std::string& line : lines) out << line << '\n';
		return;
	}
	std::ifstream in(goldenFile(), std::ios::binary);
	REQUIRE(in);
	std::vector<std::string> golden;
	for(std::string line; std::getline(in, line);) golden.push_back(line);
	std::size_t differences = 0;
	for(std::size_t i = 0; i < std::max(lines.size(), golden.size()) && differences < 10; ++i) {
		const std::string now = i < lines.size() ? lines[i] : "(none)";
		const std::string then = i < golden.size() ? golden[i] : "(none)";
		if(now == then) continue;
		++differences;
		INFO("line " << i + 1 << " was: " << then);
		CHECK(now == then);
	}
	CHECK(lines.size() == golden.size());
}
