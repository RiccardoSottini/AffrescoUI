/// @file
/// Proposals closed without being merged: the history keeps the last ones, on disk too, each readable by its
/// branch and never acceptable; and what a commit did to the live state, which its documents don't hold.

#include "Helpers.hpp"
#include "HistoryFiles.hpp"

#include <affresco/affresco.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <string>

using affresco::json;
using affresco::RevisionStatus;
using affresco::test::forgeRefs;
using affresco::test::permissionsScreen;
using affresco::test::TemporaryFolder;
using affresco::vcs::Repository;

namespace {

/// Proposes a new title as the agent, who may only change `#board`.
/// @param repository The repository, with permissionsScreen().
/// @param title The title.
/// @return What submit() answered: proposed.
affresco::RevisionResult proposeTitle(Repository& repository, const std::string& title) {
	const affresco::RevisionResult result =
	    repository.submit({{"author", "agent"}, {"message", "Retitle " + title}, {"set", {{"#title/text", title}}}});
	REQUIRE(result.status == RevisionStatus::Proposed);
	return result;
}

/// A file's row in a change, by its name.
/// @param changes The change (Screen::fileChanges()).
/// @param file The file's name.
/// @return The row, or null.
json rowOf(const json& changes, const std::string& file) {
	for(const json& row : changes["files"])
		if(row["file"] == file) return row;
	return nullptr;
}

/// A screen whose agent's changes wait for review, with a count in its live state.
constexpr const char* reviewedScreen = R"json({
	"format": "affrescoui-screen", "version": 2,
	"permissions": { "allow": ["studio"], "ask": ["agent"] },
	"state": { "count": 1 },
	"root": { "id": "root", "children": [{ "id": "title", "type": "label", "text": "One" }] } })json";

} // namespace

TEST_CASE("vcs: a rejected proposal is kept closed, with its reason, and its branch still reads") {
	const affresco::format::Rules rules;
	Repository repository(rules, permissionsScreen());
	const affresco::RevisionResult proposed = proposeTitle(repository, "Week");
	const std::string base = repository.head().id;

	REQUIRE(repository.reject(proposed.proposal, "too short"));
	CHECK(repository.proposals().empty());
	REQUIRE(repository.closedProposals().size() == 1);
	const affresco::ClosedProposalInfo closed = repository.closedProposals().front();
	CHECK(closed.id == proposed.proposal);
	CHECK(closed.author == "agent");
	CHECK(closed.message == "Retitle Week");
	CHECK(closed.base == base);
	CHECK(closed.head == proposed.commit);
	CHECK(closed.outcome == "rejected");
	CHECK(closed.reason == "too short");
	CHECK_FALSE(closed.closedAt.empty());
	CHECK(affresco::toJson(closed)["short"] == proposed.commit.substr(0, 7));

	const json patch = repository.diff(closed.base, closed.head);
	REQUIRE(patch.size() == 1);
	CHECK(patch[0]["path"] == "/root/children/1/text");
	CHECK(patch[0]["value"] == "Week");
}

TEST_CASE("vcs: a closed proposal is read-only: accept, preview, settle and its branch name refuse it") {
	const affresco::format::Rules rules;
	Repository repository(rules, permissionsScreen());
	const affresco::RevisionResult proposed = proposeTitle(repository, "Week");
	REQUIRE(repository.reject(proposed.proposal, ""));

	CHECK(repository.accept(proposed.proposal, {"studio", proposed.commit, false}));
	CHECK(repository.preview(proposed.proposal));
	CHECK(repository.resolveLeftOut(proposed.proposal, "/root", true, "user"));
	CHECK_THROWS_AS(static_cast<void>(repository.diff("HEAD", "proposal/" + std::to_string(proposed.proposal))),
	                affresco::DocumentError);
	CHECK_FALSE(repository.reject(proposed.proposal, "again"));
	CHECK(repository.head().number == 0);
	CHECK(repository.closedProposals().size() == 1);
}

TEST_CASE("vcs: a proposal accepted when it no longer applies is kept closed as failed") {
	const affresco::format::Rules rules;
	Repository repository(rules, permissionsScreen());
	const affresco::RevisionResult proposed = proposeTitle(repository, "Today");
	REQUIRE(repository.submit({{"author", "studio"}, {"remove", {"#title"}}}).status == RevisionStatus::Applied);

	const auto error = repository.accept(proposed.proposal, {"studio", proposed.commit, false});
	REQUIRE(error);
	REQUIRE(repository.closedProposals().size() == 1);
	const affresco::ClosedProposalInfo closed = repository.closedProposals().front();
	CHECK(closed.outcome == "failed");
	CHECK(closed.reason == error.value_or("").substr(0, Repository::mostClosedReason));
	CHECK(closed.reason.size() <= Repository::mostClosedReason);
}

TEST_CASE("vcs: a long reason is kept cut to 1 KiB, never inside a character") {
	const affresco::format::Rules rules;
	Repository repository(rules, permissionsScreen());
	const affresco::RevisionResult proposed = proposeTitle(repository, "Week");
	std::string reason = "x";
	for(int i = 0; i < 1000; ++i) reason += "\u00e9"; // two bytes each: byte 1024 is the second of one
	REQUIRE(repository.reject(proposed.proposal, reason));
	const std::string kept = repository.closedProposals().front().reason;
	CHECK(kept.size() == Repository::mostClosedReason - 1);
	CHECK(kept.ends_with("\u00e9"));
}

TEST_CASE("vcs: at most mostClosedProposals are kept, the oldest going first with its branch") {
	const affresco::format::Rules rules;
	Repository repository(rules, permissionsScreen());
	std::string firstHead;
	for(std::size_t i = 0; i < Repository::mostClosedProposals + 2; ++i) {
		const affresco::RevisionResult proposed = proposeTitle(repository, "Title " + std::to_string(i));
		if(i == 0) firstHead = proposed.commit;
		REQUIRE(repository.reject(proposed.proposal, "no"));
	}
	const std::vector<affresco::ClosedProposalInfo> closed = repository.closedProposals();
	REQUIRE(closed.size() == Repository::mostClosedProposals);
	CHECK(closed.front().id == 3);
	CHECK(closed.back().id == static_cast<int>(Repository::mostClosedProposals) + 2);
	// The oldest's branch is gone; a kept one still reads
	CHECK_THROWS_AS(static_cast<void>(repository.diff("HEAD", firstHead)), affresco::DocumentError);
	CHECK(repository.diff(closed.front().base, closed.front().head).size() == 1);
}

TEST_CASE("vcs: closed proposals come back from disk with their branches, and are checked as they load") {
	const affresco::format::Rules rules;
	const TemporaryFolder folder;
	const std::filesystem::path history = folder.path() / "board.history";
	affresco::ClosedProposalInfo kept;
	int open = 0;
	{
		Repository first(rules, permissionsScreen());
		first.openHistory(history);
		const affresco::RevisionResult rejected = proposeTitle(first, "Week");
		REQUIRE(first.reject(rejected.proposal, "not now"));
		open = proposeTitle(first, "Month").proposal;
		kept = first.closedProposals().front();
	}

	SUBCASE("as written") {
		Repository second(rules, permissionsScreen());
		REQUIRE(second.openHistory(history).loaded);
		REQUIRE(second.closedProposals().size() == 1);
		const affresco::ClosedProposalInfo restored = second.closedProposals().front();
		CHECK(affresco::toJson(restored) == affresco::toJson(kept));
		CHECK(second.diff(restored.base, restored.head)[0]["value"] == "Week");
		REQUIRE(second.proposals().size() == 1);
		CHECK(second.proposals().front().id == open);
		CHECK(second.accept(kept.id, {"studio", kept.head, false})); // still read-only
	}

	SUBCASE("written by hand") {
		std::string expected;
		SUBCASE("an id never used") {
			forgeRefs(history, [](json& refs) { refs["closed"][0]["id"] = refs["nextProposal"]; });
			expected = "closed[0].id: expected a proposal id below nextProposal, used once";
		}
		SUBCASE("an open proposal's id") {
			forgeRefs(history, [&](json& refs) { refs["closed"][0]["id"] = open; });
			expected = "closed[0].id: expected a proposal id below nextProposal, used once";
		}
		SUBCASE("a head that isn't a commit id") {
			forgeRefs(history, [](json& refs) { refs["closed"][0]["head"] = "HEAD"; });
			expected = "closed[0].head: expected a commit id (64 hex digits)";
		}
		SUBCASE("an outcome it never writes") {
			forgeRefs(history, [](json& refs) { refs["closed"][0]["outcome"] = "merged"; });
			expected = "closed[0].outcome";
		}
		SUBCASE("a reason too long") {
			forgeRefs(history, [](json& refs) { refs["closed"][0]["reason"] = std::string(2000, 'x'); });
			expected = "closed[0].reason: expected at most 1024 bytes";
		}
		SUBCASE("too many") {
			forgeRefs(history, [](json& refs) {
				for(std::size_t i = 0; i < Repository::mostClosedProposals; ++i)
					refs["closed"].push_back(refs["closed"][0]);
			});
			expected = "closed: expected at most 50 closed proposals";
		}
		SUBCASE("a base that isn't its branch's") {
			forgeRefs(history, [&](json& refs) { refs["closed"][0]["base"] = kept.head; });
			expected = "closed proposal " + std::to_string(kept.id) + ": its base";
		}
		Repository second(rules, permissionsScreen());
		std::string error;
		try {
			second.openHistory(history);
		} catch(const affresco::DocumentError& failure) {
			error = failure.what();
		}
		INFO("error: " << error);
		CHECK(error.contains(expected));
		CHECK(second.closedProposals().empty());
	}
}

TEST_CASE("vcs: a history written before closed proposals were kept still loads") {
	const affresco::format::Rules rules;
	const TemporaryFolder folder;
	const std::filesystem::path history = folder.path() / "board.history";
	{
		Repository first(rules, permissionsScreen());
		first.openHistory(history);
		REQUIRE(first.reject(proposeTitle(first, "Week").proposal, ""));
	}
	forgeRefs(history, [](json& refs) { refs.erase("closed"); });
	Repository second(rules, permissionsScreen());
	REQUIRE(second.openHistory(history).loaded);
	CHECK(second.closedProposals().empty());
}

TEST_CASE("vcs: what commits did to the live state is listed, oldest first, as they were submitted") {
	const affresco::format::Rules rules;
	Repository repository(rules, permissionsScreen());
	const std::string start = repository.head().id;
	REQUIRE(repository.submit({{"author", "studio"}, {"message", "Count"}, {"set", {{"/state/count", 5}}}}).status ==
	        RevisionStatus::Applied);
	REQUIRE(repository.submit({{"author", "studio"}, {"set", {{"#title/text", "Done"}}}}).status ==
	        RevisionStatus::Applied);
	REQUIRE(repository.submit({{"author", "studio"}, {"set", {{"/state/count", 6}}}}).status ==
	        RevisionStatus::Applied);

	const json all = repository.stateOperations(start, "HEAD");
	REQUIRE(all.size() == 2);
	CHECK(all[0]["path"] == "/state/count");
	CHECK(all[0]["value"] == 5);
	CHECK(all[1]["value"] == 6);
	CHECK(repository.stateOperations(1, 2).empty());          // the title only
	CHECK(repository.stateOperations("HEAD", start).empty()); // not after it
	CHECK(repository.stateOperations(0, 1) == json::array({all[0]}));
}

TEST_CASE("file changes: a commit that changed only the live state lists what it did to it") {
	affresco::Screen screen = affresco::Screen::fromString(reviewedScreen, {});
	REQUIRE(
	    screen.versions().submit({{"author", "studio"}, {"message", "Count"}, {"set", {{"/state/count", 7}}}}).status ==
	    RevisionStatus::Applied);
	const json changes = screen.fileChanges({{"to", "HEAD"}, {"file", "live state"}});
	const json row = rowOf(changes, "live state");
	REQUIRE(row.is_object());
	CHECK(row["state"] == true);
	CHECK(row["added"] == 1);
	CHECK(row["removed"] == 0);
	CHECK(row["before"] == "");
	CHECK(row["after"].get<std::string>().contains("/state/count"));
	CHECK(rowOf(screen.fileChanges({{"to", 0}}), "live state").is_null()); // the file as loaded changed nothing
}

TEST_CASE("file changes: a closed proposal reads from its base to its head, only at the head named") {
	affresco::Screen screen = affresco::Screen::fromString(reviewedScreen, {});
	const affresco::RevisionResult proposed = screen.versions().submit(
	    {{"author", "agent"}, {"message", "Retitle"}, {"set", {{"#title/text", "Two"}, {"/state/count", 2}}}});
	REQUIRE(proposed.status == RevisionStatus::Proposed);
	REQUIRE(screen.versions().reject(proposed.proposal, "keep One"));
	REQUIRE(screen.versions().submit({{"author", "studio"}, {"set", {{"#title/text", "Three"}}}}).status ==
	        RevisionStatus::Applied); // main moves on: the proposal still reads against its own base

	const json changes = screen.fileChanges({{"proposal", proposed.proposal}, {"head", proposed.commit}});
	CHECK(changes["kind"] == "proposal");
	CHECK(changes["closed"] == true);
	CHECK(changes["outcome"] == "rejected");
	CHECK(changes["reason"] == "keep One");
	CHECK(changes["head"] == proposed.commit);
	REQUIRE(changes["files"].is_array());
	CHECK_FALSE(rowOf(changes, "live state").is_null());
	const json text = screen.fileChanges(
	    {{"proposal", proposed.proposal}, {"head", proposed.commit}, {"file", changes["files"][0]["file"]}});
	const json file = rowOf(text, changes["files"][0]["file"].get<std::string>());
	CHECK(file["before"].get<std::string>().contains("One"));
	CHECK(file["after"].get<std::string>().contains("Two"));

	CHECK(screen.fileChanges({{"proposal", proposed.proposal}})["closed"] == true); // the id alone finds it too
	CHECK_THROWS_AS(
	    static_cast<void>(screen.fileChanges({{"proposal", proposed.proposal}, {"head", std::string(64, 'a')}})),
	    affresco::DocumentError);
	std::string error;
	CHECK_FALSE(screen.previewProposal(proposed.proposal, &error));
	CHECK_FALSE(screen.acceptProposal(proposed.proposal, proposed.commit, &error));
}
