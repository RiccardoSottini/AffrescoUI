/// @file
/// Who each definition of the program counts as (Repository::programAuthors()), kept from one call to the next
/// while main's head and the preview stay: after every kind of change, what a repository that kept its answers gives
/// equals what a repository that replayed the same changes works out fresh.

#include <affresco/core/DocumentRules.hpp>
#include <affresco/vcs/Repository.hpp>

#include "HistoryFiles.hpp"

#include <doctest/doctest.h>

#include <functional>
#include <string>
#include <vector>

using affresco::json;
using affresco::RevisionStatus;
using affresco::test::TemporaryFolder;
using affresco::vcs::Repository;

namespace {

/// Rules that let anything through: who wrote what is all these tests read.
class AnythingGoes final : public affresco::DocumentRules {
public:
	/// Nothing is checked.
	/// @param document The document.
	void validate([[maybe_unused]] const json& document) const override {}
	/// No node is found.
	/// @param document The document.
	/// @param id The id.
	/// @return Nothing.
	[[nodiscard]] std::optional<std::string> findNode([[maybe_unused]] const json& document,
	                                                  [[maybe_unused]] std::string_view id) const override {
		return std::nullopt;
	}
	/// No rules, so every change applies.
	/// @param document The document.
	/// @return None.
	[[nodiscard]] affresco::Permissions permissions([[maybe_unused]] const json& document) const override { return {}; }
	/// Nothing is forbidden.
	/// @param before The document before.
	/// @param after The document after.
	void checkChange([[maybe_unused]] const json& before, [[maybe_unused]] const json& after) const override {}
};

/// An observer that can't show a document holding the text "Unshowable", so the repository rolls it back.
class FussyObserver final : public affresco::VersionObserver {
public:
	/// Watches a repository.
	/// @param repository The repository; it outlives this observer.
	explicit FussyObserver(const Repository& repository) : repository_(repository) {}
	/// Refuses the document if it holds "Unshowable".
	/// @throws affresco::DocumentError Then.
	void documentChanged() override {
		if(repository_.document().dump().contains("Unshowable"))
			throw affresco::DocumentError("AffrescoUI screen: fonts.body: can't read 'gone.ttf'");
	}
	/// Does nothing.
	void proposalsChanged() override {}

private:
	const Repository& repository_; ///< See the constructor.
};

/// The screen file: a program of two files, and a feature the file ships but never installed.
/// @return The document.
json screenFile() {
	return {{"program",
	         {{"app.lisp", {{"f1", "(defn f1 [] 1)"}, {"f2", "(defn f2 [] 2)"}, {"f3", "(defn f3 [] 3)"}}},
	          {"util.lisp", {{"g", "(defn g [] 0)"}}},
	          {"features/count/count.lisp", {{"count-flip", "(defn count-flip [] 1)"}}}}},
	        {"features", {{"count", {{"enabled", false}, {"provides", json::object()}}}}}};
}

/// A revision that sets values.
/// @param author Its author.
/// @param values `{pointer: value}`.
/// @return The revision.
json setting(const std::string& author, json values) {
	return {{"author", author}, {"message", "m"}, {"set", std::move(values)}};
}

/// Applies a revision that must apply.
/// @param repository The repository.
/// @param revision The revision.
void applied(Repository& repository, const json& revision) {
	REQUIRE(repository.submit(revision).status == RevisionStatus::Applied);
}

/// One step of the series: what it does to a repository.
using Step = std::function<void(Repository&)>;

/// The series: program edits by two authors, a person's restore and a revert, a feature installed and its
/// origin taken away, a proposal previewed and its preview ended, an edit the observer can't show, and a proposal
/// rejected.
/// @return The steps, in order.
std::vector<Step> series() {
	return {
	    [](Repository& r) { applied(r, setting("agent/a", {{"/program/app.lisp/f1", "(defn f1 [] 10)"}})); },
	    [](Repository& r) { applied(r, setting("agent/b", {{"/program/app.lisp/f2", "(defn f2 [] 20)"}})); },
	    [](Repository& r) { applied(r, setting("agent/b", {{"/program/util.lisp/h", "(defn h [] 5)"}})); },
	    [](Repository& r) { applied(r, r.restoreRevision(json(0), "user")); },
	    [](Repository& r) { applied(r, setting("agent/a", {{"/program/app.lisp/f3", "(defn f3 [] 30)"}})); },
	    [](Repository& r) { applied(r, r.revertRevision(json(5), "user")); },
	    [](Repository& r) { applied(r, setting("user", {{"/program/app.lisp/f2", "(defn f2 [] 20)"}})); },
	    [](Repository& r) { applied(r, setting("agent/c", {{"/features/count/release", "1.0.0"}})); },
	    [](Repository& r) {
		    applied(r, {{"author", "agent/c"}, {"message", "m"}, {"remove", {"/features/count/release"}}});
	    },
	    [](Repository& r) {
		    REQUIRE(r.propose(setting("agent/d", {{"/program/app.lisp/f1", "(defn f1 [] 100)"}})).status ==
		            RevisionStatus::Proposed);
	    },
	    [](Repository& r) { REQUIRE_FALSE(r.preview(1)); },
	    [](Repository& r) { r.endPreview(); },
	    [](Repository& r) { REQUIRE_FALSE(r.preview(1)); },
	    [](Repository& r) {
		    CHECK(r.submit(setting("agent/a", {{"/program/app.lisp/f3", "Unshowable"}})).status ==
		          RevisionStatus::Rejected);
	    },
	    [](Repository& r) { CHECK(r.reject(1, "no")); },
	    [](Repository& r) { applied(r, setting("agent/b", {{"/program/app.lisp/f1", "(defn f1 [] 11)"}})); },
	};
}

/// What a repository that replayed the first steps of the series works out, asked once at the end.
/// @param rules The rules.
/// @param count How many steps.
/// @return programAuthors().
json replayed(const AnythingGoes& rules, std::size_t count) {
	Repository fresh(rules, screenFile());
	FussyObserver observer(fresh);
	fresh.setObserver(&observer);
	const std::vector<Step> steps = series();
	for(std::size_t n = 0; n < count; ++n) steps[n](fresh);
	return fresh.programAuthors();
}

} // namespace

TEST_CASE("vcs authors: the authors kept between calls equal those worked out fresh, after every kind of change") {
	const AnythingGoes rules;
	Repository kept(rules, screenFile());
	FussyObserver observer(kept);
	kept.setObserver(&observer);
	const std::vector<Step> steps = series();
	CHECK(kept.programAuthors() == replayed(rules, 0));
	for(std::size_t n = 0; n < steps.size(); ++n) {
		CAPTURE(n);
		steps[n](kept);
		const json first = kept.programAuthors();
		CHECK(first == replayed(rules, n + 1));
		CHECK(kept.programAuthors() == first); // asked again, unchanged
	}
}

TEST_CASE("vcs authors: what the series credits, step by step") {
	const AnythingGoes rules;
	Repository repository(rules, screenFile());
	const std::vector<Step> steps = series();
	const auto run = [&](std::size_t from, std::size_t to) {
		for(std::size_t n = from; n < to; ++n) steps[n](repository);
	};
	CHECK(repository.programAuthors()["features/count/count.lisp"]["count-flip"] == "file"); // never installed
	run(0, 3);
	json authors = repository.programAuthors();
	CHECK(authors["app.lisp"]["f1"] == "agent/a");
	CHECK(authors["app.lisp"]["f2"] == "agent/b");
	CHECK(authors["util.lisp"]["h"] == "agent/b");
	run(3, 4); // the person restores the screen file: what it brings back stays the file's
	authors = repository.programAuthors();
	CHECK(authors["app.lisp"]["f1"] == "file");
	CHECK_FALSE(authors["util.lisp"].contains("h"));
	run(4, 7); // the person writes agent/b's text again: it stays agent/b's
	CHECK(repository.programAuthors()["app.lisp"]["f2"] == "agent/b");
	run(7, 9); // installed, then its origin taken away: the feature's for good
	CHECK(repository.programAuthors()["features/count/count.lisp"]["count-flip"] == "feature:count");
	run(9, 11); // a preview: what the proposal changes is its author's
	CHECK(repository.programAuthors()["app.lisp"]["f1"] == "agent/d");
	run(11, 12);
	CHECK(repository.programAuthors()["app.lisp"]["f1"] == "file");
}

TEST_CASE("vcs authors: a person's gesture keeps the author of what it rewrites, and the mark is kept on disk") {
	const AnythingGoes rules;
	const TemporaryFolder folder;
	{
		Repository repository(rules, screenFile());
		repository.openHistory(folder.path() / "app.history");
		applied(repository, setting("agent/a", {{"/program/app.lisp/f1", "(defn f1 [] 10)"}}));
		REQUIRE(repository.commitGesture(setting("user", {{"/program/app.lisp/f1", "(defn f1 [] 10 1)"},
		                                                  {"/program/app.lisp/f4", "(defn f4 [] 4)"}})) ==
		        std::nullopt);
		CHECK(repository.head().author == "user"); // the history says who did it
		const json authors = repository.programAuthors();
		CHECK(authors["app.lisp"]["f1"] == "agent/a"); // the code runs as who wrote it
		CHECK(authors["app.lisp"]["f4"] == "user");    // what the gesture adds is the person's
		// The mark counts only on the person's commits: an agent's so marked is its own, as any of its commits
		REQUIRE(repository.commitGesture(setting("agent/b", {{"/program/app.lisp/f2", "(defn f2 [] 22)"}})) ==
		        std::nullopt);
		CHECK(repository.programAuthors()["app.lisp"]["f2"] == "agent/b");
		// The person's own edit, not a gesture, is theirs
		applied(repository, setting("user", {{"/program/app.lisp/f3", "(defn f3 [] 33)"}}));
		CHECK(repository.programAuthors()["app.lisp"]["f3"] == "user");
	}
	Repository reloaded(rules, screenFile());
	REQUIRE(reloaded.openHistory(folder.path() / "app.history").loaded);
	const json authors = reloaded.programAuthors();
	CHECK(authors["app.lisp"]["f1"] == "agent/a");
	CHECK(authors["app.lisp"]["f2"] == "agent/b");
	CHECK(authors["app.lisp"]["f3"] == "user");
	// The person rewrites it, then restores the gesture's revision: its text is the agent's again, as it was then
	applied(reloaded, setting("user", {{"/program/app.lisp/f1", "(defn f1 [] 12)"}}));
	CHECK(reloaded.programAuthors()["app.lisp"]["f1"] == "user");
	applied(reloaded, reloaded.restoreRevision(json(2), "user"));
	CHECK(reloaded.programAuthors()["app.lisp"]["f1"] == "agent/a");
	CHECK(reloaded.programAuthors()["app.lisp"]["f4"] == "user");
}
