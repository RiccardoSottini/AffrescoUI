/// @file
/// @brief Unit tests for the commit details a peer with data rules reads: they follow those rules. A commit's `run`
/// (the steps it ran) and `undo` (what it undid) can quote values the rules hide, so such a peer gets neither, in
/// "committed", in hello's and getDocument's `head`, and in getHistory's entries; every other peer gets them whole.

#include "Helpers.hpp"

#include <affresco/channel/Session.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <ranges>
#include <string>

using affresco::json;
using affresco::test::MemoryChannel;

namespace {

/// @brief The permissions screen, whose data rules hide the state's `count` from "viewer".
/// @return The document.
json limitedScreen() {
	json document = affresco::test::permissionsScreen();
	document["permissions"]["data"] = json::array({{{"author", "viewer"}, {"never", {"/state/count"}}}});
	return document;
}

/// @brief A screen under version control, with a reviewer and a peer whose reads are limited.
struct Peers {
	const affresco::format::Rules rules;                                  ///< The screen format.
	affresco::vcs::Repository versions{rules, limitedScreen()};           ///< The screen.
	/// @brief What the studio is sent.
	MemoryChannel studioChannel, viewerChannel;                           ///< What the viewer is sent.
	affresco::channel::Session studio{studioChannel, versions, "studio"}; ///< Changes anything.
	affresco::channel::Session viewer{viewerChannel, versions, "viewer"}; ///< Reads all but the count.

	/// @brief Lands a commit with run steps, which set the hidden count: the agent proposes them (run steps always wait
	/// for a review), and the person accepts.
	Peers() {
		const auto proposed =
		    versions.submit({{"author", "agent"}, {"run", json::array({{{"set", "state.count"}, {"to", 41}}})}});
		(void)versions.accept(proposed.proposal, {"user", versions.proposals().back().head, false});
	}
};

/// @brief The last message of a type a peer was sent.
/// @param channel The peer's channel.
/// @param type The type.
/// @return It, or null.
json last(const MemoryChannel& channel, const std::string& type) {
	const auto found = std::ranges::find_if(channel.sent | std::views::reverse,
	                                        [&](const json& m) { return m.value("type", "") == type; });
	return found == (channel.sent | std::views::reverse).end() ? json() : *found;
}

} // namespace

TEST_CASE("commit details: the commit lands with its run steps") {
	const Peers peers;
	REQUIRE(peers.versions.head().number == 1);
	CHECK(peers.versions.head().run.size() == 1);
}

TEST_CASE("commit details: \"committed\" carries the run for the reviewer only") {
	const Peers peers;
	const json reviewer = last(peers.studioChannel, "committed");
	const json limited = last(peers.viewerChannel, "committed");
	REQUIRE(reviewer.is_object());
	REQUIRE(limited.is_object());
	CHECK(reviewer.contains("run"));
	CHECK_FALSE(limited.contains("run"));
	CHECK_FALSE(limited.contains("undo"));
	// The rest is the same
	json without = reviewer;
	without.erase("run");
	CHECK(without == limited);
}

TEST_CASE("commit details: hello's and getDocument's head follow the data rules") {
	Peers peers;
	MemoryChannel later, laterStudio;
	const affresco::channel::Session viewer(later, peers.versions, "viewer");
	const affresco::channel::Session studio(laterStudio, peers.versions, "studio");
	CHECK_FALSE(last(later, "hello")["head"].contains("run"));
	CHECK(last(laterStudio, "hello")["head"].contains("run"));

	peers.viewerChannel.receive(R"({"type": "getDocument", "id": 2})");
	peers.studioChannel.receive(R"({"type": "getDocument", "id": 2})");
	const json limited = last(peers.viewerChannel, "document");
	const json reviewer = last(peers.studioChannel, "document");
	REQUIRE(limited.is_object());
	CHECK_FALSE(limited["head"].contains("run"));
	CHECK(reviewer["head"].contains("run"));
}

TEST_CASE("commit details: getHistory's entries follow the data rules") {
	Peers peers;
	peers.viewerChannel.receive(R"({"type": "getHistory", "id": 3})");
	peers.studioChannel.receive(R"({"type": "getHistory", "id": 3})");
	const json limited = last(peers.viewerChannel, "history");
	const json reviewer = last(peers.studioChannel, "history");
	REQUIRE(limited["entries"].size() == 2);
	REQUIRE(reviewer["entries"].size() == 2);
	CHECK(std::ranges::none_of(limited["entries"], [](const json& e) { return e.contains("run"); }));
	CHECK(reviewer["entries"][1].contains("run"));
}
