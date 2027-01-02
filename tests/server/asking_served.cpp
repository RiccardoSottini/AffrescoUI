/// @file
/// A served app asked in words, over real connections: the live binding's `ask`, `POST /api/ask`, and an asking that
/// ends as a change the owner accepts. The model's answers are written down: none is ever called.

#include "Changed.hpp"
#include "Served.hpp"

#include <future>
#include <memory>
#include <string>

namespace affresco::serving {

namespace {

using test::call;
using test::Evening;
using test::HttpClient;

/// The answers of these tests, by the words they answer.
/// @return Them.
std::shared_ptr<ask::Model> answers() {
	const std::string dishes =
	    server::test::Edited()
	        .replace("menu", "models.lisp", "dishes", ":left (",
			         ":allergens (list :of (string) :maxItems 14 :default [])\n           :left (")
	        .text("menu", "models.lisp", "dishes");
	const json change = {{"kind", "proposal"},
	                     {"message", "Dishes say their allergens."},
	                     {"set", {{"/server/program/menu/models.lisp/dishes", dishes}}}};
	const auto one = [](const std::string& words, json answer) { return json{{"words", words}, {"answer", answer}}; };
	return std::make_shared<ask::Written>(json{
	    {"resource", "assistant"},
	    {"answers",
		 {one("What is there to eat?",
		      json::array({{{"look", "read"}, {"query", "menu"}}, {{"kind", "words"}, {"message", "Carbonara."}}})),
		  one("Our order, please.", {{"kind", "command"},
		                             {"message", "Two carbonaras?"},
		                             {"command", "placeOrder"},
		                             {"with", server::test::carbonara()}}),
		  one("Could dishes say their allergens?", change)}}});
}

/// The body of an HTTP answer. @param answer It. @return The body, as JSON.
json bodyOf(const std::string& answer) { return json::parse(answer.substr(answer.find("\r\n\r\n") + 4)); }

} // namespace

TEST_CASE("asking, served: words, then a command that waits for the person, over the live binding") {
	const Evening evening({}, test::usualDishes(), false, answers());
	const auto guest = evening.guest();
	guest->say(call("ask", 1, {{"words", "What is there to eat?"}}));
	CHECK(guest->hear("answer") == json{{"type", "answer"}, {"id", 1}, {"kind", "words"}, {"message", "Carbonara."}});

	guest->say(call("ask", 2, {{"words", "Our order, please."}}));
	const json offered = guest->hear("answer");
	CHECK(offered["kind"] == "command");
	CHECK(offered["command"] == "placeOrder");
	guest->say(call("read", 3, {{"query", "tableOrder"}}));
	CHECK(guest->hear("result")["value"].is_null()); // nothing was ordered: the person runs it, or doesn't
	guest->say(call("run", 4, {{"command", offered["command"]}, {"key", "k1"}, {"with", offered["with"]}}));
	(void)guest->hear("done");

	guest->say(call("ask", 5, {{"words", 7}}));
	const json refused = guest->hear("refused");
	CHECK(refused["id"] == 5);
	CHECK(refused["kind"] == "shape");
}

TEST_CASE("asking, served: over HTTP, at once or as an event stream, and only by who is signed in") {
	const Evening evening({}, test::usualDishes(), false, answers());
	const std::string body = json{{"words", "What is there to eat?"}}.dump();
	const std::string typed = "Content-Type: application/json\r\n";
	const std::string signedIn = typed + "Authorization: Bearer " + evening.device() + "\r\n";
	HttpClient client(evening.serving->port());
	CHECK(client.ask("POST", "/api/ask", typed, body).contains(" 401 "));
	const std::string answer = client.ask("POST", "/api/ask", signedIn, body);
	CHECK(answer.contains(" 200 "));
	CHECK(bodyOf(answer) == json{{"kind", "words"}, {"message", "Carbonara."}});
	CHECK(client.ask("POST", "/api/ask", signedIn, "[1").contains(" 422 "));

	HttpClient stream(evening.serving->port());
	REQUIRE(stream.send(stream.request("POST", "/api/ask", signedIn + "Accept: text/event-stream\r\n", body)));
	const std::string told = stream.readTo("Carbonara.\"}");
	CHECK(told.contains("text/event-stream"));
	CHECK(told.contains("event: answer"));

	const json found = bodyOf(client.ask("GET", "/.well-known/affrescoui"));
	CHECK(found["takes"]["ask"] == true);
}

TEST_CASE("asking, served: what the app can't do becomes a proposal, which only its reviewer decides") {
	const Evening evening({}, test::usualDishes(), true, answers());
	const auto guest = evening.guest();
	guest->say(call("ask", 1, {{"words", "Could dishes say their allergens?"}}));
	const json made = guest->hear("answer");
	REQUIRE_MESSAGE(made["kind"] == "proposal", made.dump());
	REQUIRE(made.contains("proposal"));
	CHECK_FALSE(made.contains("evidence")); // it names rules a guest never reads

	guest->say(call("decide", 2, {{"proposal", made["proposal"]}, {"decision", "accept"}}));
	CHECK(guest->hear("refused")["kind"] == "rule");
	const auto owner = evening.welcomed({{"token", evening.owner}, {"client", "console"}});
	owner->say(call("review", 3, {{"proposal", made["proposal"]}}));
	const json shown = owner->hear();
	CHECK_MESSAGE(shown.dump().contains("Dishes say their allergens."), shown.dump());
	CHECK(shown.dump().contains("Could dishes say their allergens?"));
}

TEST_CASE("asking, served: with nobody to answer it, it is refused and never pretended") {
	const Evening evening;
	const auto guest = evening.guest();
	guest->say(call("ask", 1, {{"words", "What is there to eat?"}}));
	CHECK(guest->hear("refused")["id"] == 1);
	HttpClient client(evening.serving->port());
	CHECK_FALSE(
	    client.ask("POST", "/api/ask", "Content-Type: application/json\r\n", R"({"words":"x"})").contains(" 200 "));
	CHECK(bodyOf(client.ask("GET", "/.well-known/affrescoui"))["takes"]["ask"] == false);
}

} // namespace affresco::serving
