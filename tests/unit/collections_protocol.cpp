/// @file
/// Unit tests for getDocument's "collections" (channel::Session::setCollections()): a peer gets what the host's
/// callback gives, asked on each read; a host without it adds none; a peer whose reads are limited never gets it and
/// the host is never asked.

#include "Helpers.hpp"

#include <affresco/channel/Session.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/vcs/Repository.hpp>
#include <doctest/doctest.h>

using affresco::json;
using affresco::test::MemoryChannel;

namespace {

/// A collection as the screen gives one.
/// @return It.
json collection() {
	return {{"address", "/root/children/1"},
	        {"count", 20},
	        {"kind", "records"},
	        {"fields", {{{"name", "title"}, {"type", "text"}}, {{"name", "due"}, {"type", "date"}}}},
	        {"roles", {{"title", "title"}, {"date", "due"}}}};
}

/// Asks for the document and gives the answer.
/// @param channel The peer's channel.
/// @param id The message's id.
/// @return The last message the peer received.
json documentAnswer(MemoryChannel& channel, int id) {
	channel.receive(json{{"type", "getDocument"}, {"id", id}}.dump());
	REQUIRE_FALSE(channel.sent.empty());
	return channel.sent.back();
}

} // namespace

TEST_CASE("collections protocol: getDocument carries the host's collections, read on each request, none not said") {
	const affresco::format::Rules rules;
	affresco::vcs::Repository versions(rules, affresco::test::permissionsScreen());
	MemoryChannel channel;
	affresco::channel::Session session(channel, versions, "agent");
	CHECK_FALSE(documentAnswer(channel, 1).contains("collections")); // off by default

	int asked = 0;
	session.setCollections([&asked] {
		++asked;
		return json::array({collection()});
	});
	const json answer = documentAnswer(channel, 2);
	CHECK(answer.value("type", "") == "document");
	CHECK(answer["collections"] == json::array({collection()}));
	documentAnswer(channel, 3);
	CHECK(asked == 2);

	session.setCollections([] { return json::array(); });
	CHECK_FALSE(documentAnswer(channel, 4).contains("collections")); // none: not said, as before
}

TEST_CASE("collections protocol: a peer whose reads are limited gets none, and the host is never asked") {
	json screen = affresco::test::permissionsScreen();
	screen["permissions"]["data"] = json::array({{{"author", "agent"}, {"read", json::array({"/state/secret"})}}});
	const affresco::format::Rules rules;
	affresco::vcs::Repository versions(rules, screen);
	MemoryChannel channel;
	affresco::channel::Session session(channel, versions, "agent");
	bool asked = false;
	session.setCollections([&asked] {
		asked = true;
		return json::array({collection()});
	});
	const json answer = documentAnswer(channel, 1);
	CHECK(answer.value("type", "") == "document");
	CHECK_FALSE(answer.contains("collections"));
	CHECK_FALSE(asked);
}
