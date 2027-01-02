/// @file
/// GraphQL in a server that is served whole: signed in as anyone else, and heard by those on the live binding.

#include "Served.hpp"

#include <doctest/doctest.h>

#include <string>

namespace affresco::serving {

using namespace test;

namespace {

/// Sends an operation. @param client The connection. @param secret Who asks: a session or a token.
/// @param operation It. @return The answer, its head and its body.
std::string asked(HttpClient& client, const std::string& secret, const std::string& operation) {
	return client.ask("POST", "/graphql", "Authorization: Bearer " + secret + "\r\nContent-Type: application/json\r\n",
	                  json{{"query", operation}}.dump());
}

} // namespace

TEST_CASE("graphql served: a table orders in GraphQL, and the kitchen hears it on the live binding") {
	const Evening osteria;
	HttpClient client(osteria.serving->port());
	CHECK(client.ask("GET", "/.well-known/affrescoui").contains("\"graphql\":\"/graphql\""));
	const auto kitchen = osteria.kitchen();
	kitchen->say(call("watch", 1, {{"query", "kitchenBoard"}}));
	(void)kitchen->hear("result");

	const std::string session = osteria.device();
	CHECK(asked(client, session, "{ menu { name price } }").contains("Carbonara"));
	const std::string placed = asked(
	    client, session,
	    R"(mutation { placeOrder(input: {lines: [{dish: "dish_carbonara", count: 2}]}) { order { total } undo } })");
	REQUIRE_MESSAGE(placed.starts_with("HTTP/1.1 200 OK"), placed);
	CHECK(placed.contains("\"total\":2800"));
	CHECK(kitchen->hear("change")["patch"].size() == 1);

	CHECK(asked(client, session, "{ kitchenBoard { id } }").starts_with("HTTP/1.1 422")); // not in a guest's schema
	CHECK(asked(client, "nobody's", "{ menu { name } }").starts_with("HTTP/1.1 401"));
}

TEST_CASE("graphql served: an event stream ends with the session that asked for it") {
	const Evening osteria;
	const std::string session = osteria.device();
	const std::string who = "Authorization: Bearer " + session + "\r\nContent-Type: application/json\r\n";
	HttpClient watching(osteria.serving->port());
	watching.send(watching.request("POST", "/graphql", who + "Accept: text/event-stream\r\n",
	                               json{{"query", "subscription { tableOrder { total } }"}}.dump()));
	CHECK(watching.readTo("\n\n").contains("text/event-stream"));
	osteria.serving->signIn().leaveWith(session);
	CHECK(watching.closed());
}

} // namespace affresco::serving
