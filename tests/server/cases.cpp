/// @file
/// The example's own cases run and hold, and a case that doesn't hold says why.

#include "Osteria.hpp"

#include <affresco/server/Cases.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>

using namespace affresco;
using namespace affresco::server;
using namespace affresco::server::test;

namespace {

/// Every access case of the example. @return Them.
std::vector<Case> everyCase() {
	std::vector<Case> all;
	for(const char* area : {"menu", "orders", "kitchen", "payments"})
		for(Case& one : readCases(std::string(AFFRESCOUI_EXAMPLES) + "/osteria/server/" + area + "/access.cases.lisp"))
			all.push_back(std::move(one));
	return all;
}

} // namespace

TEST_CASE("the example's access cases hold") {
	const std::vector<Case> cases = everyCase();
	CHECK(cases.size() == 14);
	for(const Case& one : cases) {
		const CaseOutcome outcome = play(osteria(), one);
		CHECK_MESSAGE(outcome.holds, one.file << ": " << one.name << ": " << outcome.why);
	}
}

TEST_CASE("a case that doesn't hold says why") {
	std::vector<Case> cases = everyCase();
	Case& first = cases.front();
	first.expect = "missing";
	CHECK(play(osteria(), first).why == "it expects missing, and got allowed");
	Case& finished = *std::ranges::find(cases, "nobody orders a dish that is finished", &Case::name);
	finished.reason = "paidIsFinal";
	CHECK(play(osteria(), finished).why == R"("paidIsFinal" isn't what gives the answer: "neverOversell" is)");
	finished.given["dishes"][0]["price"] = "a lot";
	CHECK(play(osteria(), finished).why.starts_with("its :given can't be stored: "));
	CHECK_THROWS_AS((void)readCases("nowhere.lisp"), ProgramError);
}
