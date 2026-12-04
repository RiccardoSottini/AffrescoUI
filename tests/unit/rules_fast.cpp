/// @file
/// @brief The rules' shortcuts reach the full judge's verdict: one Rules kept across a sequence of revisions (its
/// memos warm, verify mode on) judges each as a fresh Rules does, message for message.

#include "CheckerCorpus.hpp"
#include "Helpers.hpp"

#include <doctest/doctest.h>

#include <string>

using affresco::json;
namespace corpus = affresco::test::corpus;

namespace {

/// @brief A Rules made in verify mode: each shortcut also runs the full judge and throws std::logic_error on a
/// difference.
/// @return It.
affresco::format::Rules verifyingRules() {
	affresco::test::verifyNextRuntimes(true);
	affresco::format::Rules rules;
	affresco::test::verifyNextRuntimes(false);
	return rules;
}

/// @brief A document with one more state change.
/// @param document The document.
/// @param step Which change: each gives the key another value.
/// @return It.
json withStateStep(const json& document, int step) {
	json changed = document;
	changed["state"]["corpusStep"] = step;
	return changed;
}

/// @brief Judges a revision by a kept Rules and by a fresh one, and checks both say the same.
/// @param kept The kept Rules.
/// @param before The document before.
/// @param after The document after.
/// @param what What the revision is, for a failure's message.
void judgeBoth(const affresco::format::Rules& kept, const json& before, const json& after, const std::string& what) {
	INFO(what);
	const std::string fresh = corpus::outcomeOf([&] { affresco::format::Rules().checkChange(before, after); });
	CHECK(corpus::outcomeOf([&] { kept.checkChange(before, after); }) == fresh);
	const std::string own = corpus::outcomeOf([&] { affresco::format::Rules().checkOwnChange(before, after); });
	CHECK(corpus::outcomeOf([&] { kept.checkOwnChange(before, after); }) == own);
	const std::string valid = corpus::outcomeOf([&] { affresco::format::Rules().validate(after); });
	CHECK(corpus::outcomeOf([&] { kept.validate(after); }) == valid);
}

/// @brief One document in how many the corpus tests judge: in eight, in 24 under a sanitizer, which runs them many
/// times slower (AFFRESCOUI_FULL_CORPUS=1 judges all of them).
constexpr std::size_t sampleEvery = affresco::test::underSanitizer() ? 24 : 8;

} // namespace

TEST_CASE("rules fast paths: a kept Rules judges every revision of the corpus as a fresh one does") {
	for(const corpus::Document& document : corpus::sampled(corpus::documents(), sampleEvery)) {
		const affresco::format::Rules kept = verifyingRules();
		const json& start = document.document;
		judgeBoth(kept, start, withStateStep(start, 1), document.name + ": a state step");
		judgeBoth(kept, withStateStep(start, 1), withStateStep(start, 2), document.name + ": another state step");
		for(const corpus::Variant& revision : corpus::revisions(document)) {
			const std::string what = document.name + ": " + revision.name;
			judgeBoth(kept, start, revision.document, what);
			// Then a state-only revision of what it made, and back: the memos now hold the revision's document
			const json next = withStateStep(revision.document, 3);
			judgeBoth(kept, revision.document, next, what + ", then a state step");
			judgeBoth(kept, next, start, what + ", then back");
		}
	}
}

TEST_CASE("rules fast paths: a key of another shape is checked, and setters and copies forget the memos") {
	for(const corpus::Document& document : corpus::sampled(corpus::documents(), sampleEvery)) {
		affresco::format::Rules kept = verifyingRules();
		const json& start = document.document;
		const json first = withStateStep(start, 1);
		judgeBoth(kept, start, first, document.name + ": a state step");
		json reshaped = first;
		reshaped["state"]["corpusStep"] = json::array({json::object({{"a", 1}})}); // another shape: the checker runs
		judgeBoth(kept, first, reshaped, document.name + ": a state step of another shape");
		if(reshaped["state"].is_object() && !reshaped["state"].empty()) {
			json emptied = reshaped;
			emptied["state"].erase(emptied["state"].begin()); // a key gone, the others moved up
			judgeBoth(kept, reshaped, emptied, document.name + ": a state key taken away");
		}
		// The setters forget what the memos hold: the rules judge as fresh ones given the same inputs
		kept.addNativeAction("corpusNative");
		affresco::format::Rules native;
		native.addNativeAction("corpusNative");
		const json second = withStateStep(start, 2);
		CHECK(corpus::outcomeOf([&] { kept.checkChange(first, second); }) ==
		      corpus::outcomeOf([&] { native.checkChange(first, second); }));
		kept.setServices(nullptr);
		kept.setData(nullptr);
		CHECK(corpus::outcomeOf([&] { kept.checkChange(second, first); }) ==
		      corpus::outcomeOf([&] { native.checkChange(second, first); }));
		const affresco::format::Rules copy = kept; // a copy starts with empty memos, and judges the same
		CHECK(corpus::outcomeOf([&] { copy.checkChange(first, second); }) ==
		      corpus::outcomeOf([&] { native.checkChange(first, second); }));
	}
}
