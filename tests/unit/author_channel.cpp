/// @file
/// @brief Unit tests for the name a peer gives itself (a message's "author"): at most 64 bytes, without control
/// characters, so that what history, the run log and every other peer show stays bounded and one line.

#include "Helpers.hpp"

#include <affresco/channel/Session.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <string>

using affresco::json;
using affresco::test::MemoryChannel;

namespace {

/// @brief The refusal of a name over the bounds.
constexpr const char* refusal = "author: at most 64 bytes, no control characters";

/// @brief A screen under version control, and a channel for a peer.
struct Peer {
	const affresco::format::Rules rules;                                    ///< The screen format.
	affresco::vcs::Repository versions{rules, affresco::test::permissionsScreen()}; ///< The screen.
	MemoryChannel channel;                                                  ///< What the peer is sent.
};

/// @brief A revision the studio may make at once, named by the peer.
/// @param author The name it gives itself.
/// @return The message.
std::string revisionBy(const std::string& author) {
	return json{{"type", "revision"}, {"id", 7}, {"author", author}, {"set", {{"#title/text", "Mine"}}}}.dump();
}

} // namespace

TEST_CASE("author: a name over 64 bytes is refused, and nothing reaches the history") {
	Peer peer;
	const affresco::channel::Session studio(peer.channel, peer.versions, "studio");
	peer.channel.sent.clear();
	peer.channel.receive(revisionBy(std::string(65, 'x')));
	REQUIRE(peer.channel.sent.size() == 1);
	CHECK(peer.channel.sent[0] == json{{"type", "rejected"}, {"error", refusal}, {"id", 7}});
	CHECK(peer.versions.head().number == 0);
	CHECK(peer.versions.log().size() == 1);
}

TEST_CASE("author: a name with a line break or another control character is refused") {
	Peer peer;
	const affresco::channel::Session studio(peer.channel, peer.versions, "studio");
	for(const std::string& author : {std::string("claude\nFAKE: approved"), std::string("a\x1b[2J"),
	                                std::string(1, '\0') + "x", std::string("tab\there"), std::string("del\x7f")}) {
		CAPTURE(author);
		peer.channel.sent.clear();
		peer.channel.receive(revisionBy(author));
		REQUIRE(peer.channel.sent.size() == 1);
		CHECK(peer.channel.sent[0] == json{{"type", "rejected"}, {"error", refusal}, {"id", 7}});
	}
	CHECK(peer.versions.head().number == 0);
}

TEST_CASE("author: a name of 64 bytes, UTF-8 included, is kept after the channel's") {
	Peer peer;
	const affresco::channel::Session studio(peer.channel, peer.versions, "studio");
	const std::string author = std::string(60, 'x') + "\xc3\xa9\xc3\xa9"; // 64 bytes: "é" is two
	peer.channel.sent.clear();
	peer.channel.receive(revisionBy(author));
	CHECK(peer.versions.head().number == 1);
	CHECK(peer.versions.head().author == "studio/" + author);
}

TEST_CASE("author: a relayed request with a name over the bounds is refused, never relayed") {
	Peer peer;
	affresco::channel::Session agent(peer.channel, peer.versions, "agent");
	int relayed = 0;
	agent.onRelay.connect([&relayed](const json&) { ++relayed; });
	peer.channel.sent.clear();
	peer.channel.receive(json{{"type", "request"}, {"id", 3}, {"author", std::string(100, 'y')}, {"text", "hi"}}.dump());
	CHECK(relayed == 0);
	REQUIRE(peer.channel.sent.size() == 1);
	CHECK(peer.channel.sent[0] == json{{"type", "rejected"}, {"error", refusal}, {"id", 3}});
}
