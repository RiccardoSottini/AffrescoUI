/// @file
/// Grants on a server that is served: handed on over HTTP, and taken back under those who are connected with one.

#include "Served.hpp"

#include <doctest/doctest.h>

#include <string>

namespace affresco::serving {

using namespace test;

namespace {

/// Asks about grants. @param osteria The server. @param secret Who asks. @param method The method.
/// @param path The path after `/sign-in/grants`. @param body The body. @param lines More header lines.
/// @return The answer, its head and its body.
std::string grants(const Evening& osteria, const std::string& secret, const std::string& method,
                   const std::string& path = "", const json& body = nullptr, const std::string& lines = "") {
	HttpClient client(osteria.serving->port());
	return client.ask(method, "/sign-in/grants" + path,
	                  "Authorization: Bearer " + secret + "\r\nContent-Type: application/json\r\n" + lines,
	                  body.is_null() ? "" : body.dump());
}

/// The body of an answer. @param answer It. @return It.
json bodyOf(const std::string& answer) { return json::parse(answer.substr(answer.find("\r\n\r\n"))); }

} // namespace

TEST_CASE("grants served: what may not be handed on, and by whom") {
	const Evening osteria;
	const std::string session = osteria.device();
	const json fine = {{"to", "agent/assistant"}};
	CHECK(grants(osteria, "nobody's", "POST", "", fine).starts_with("HTTP/1.1 401"));
	CHECK(grants(osteria, session, "POST", "", fine, "Origin: https://elsewhere.example\r\n")
	          .starts_with("HTTP/1.1 403"));
	CHECK(grants(osteria, session, "POST", "", {{"to", "x"}, {"roles", {"owner"}}}).starts_with("HTTP/1.1 403"));
	CHECK(grants(osteria, session, "POST", "", {{"to", "x"}, {"names", {{"table", 8}}}}).starts_with("HTTP/1.1 422"));
	CHECK(grants(osteria, session, "POST", "", {{"grant", "(grant (run endDay))"}}).starts_with("HTTP/1.1 422"));
	CHECK(grants(osteria, session, "POST", "", {{"to", std::string(9000, 'x')}}).starts_with("HTTP/1.1 413"));
	CHECK(grants(osteria, session, "POST", "/take-back", {{"place", "0123456789abcdef"}}).starts_with("HTTP/1.1 404"));
	CHECK(bodyOf(grants(osteria, session, "GET"))["grants"].empty());
}

TEST_CASE("grants served: an assistant's grant works within itself, and ends at once under it") {
	const Evening osteria;
	const std::string session = osteria.device();
	const std::string answer = grants(osteria, session, "POST", "", {{"grant", R"((grant "It may order, up to 30 euros."
	      :to agent/assistant :may [read placeOrder] :when (<= it.total 3000) :runs 5))"}});
	REQUIRE_MESSAGE(answer.starts_with("HTTP/1.1 200"), answer);
	const json given = bodyOf(answer);
	const auto agent = osteria.welcomed({{"code", given["code"]}});
	agent->say(call("run", 1, {{"command", "placeOrder"}, {"with", server::test::carbonara(3)}, {"key", "a"}}));
	CHECK(agent->hear("refused")["kind"] == "rule"); // 42 euros
	agent->say(call("run", 2, {{"command", "placeOrder"}, {"with", server::test::carbonara(2)}, {"key", "b"}}));
	(void)agent->hear("done");
	agent->say(call("watch", 3, {{"query", "tableOrder"}}));
	CHECK(agent->hear("result")["value"]["total"] == 2800);
	const json listed = bodyOf(grants(osteria, session, "GET"))["grants"];
	REQUIRE(listed.size() == 1);
	CHECK(listed[0]["used"] == 1);
	CHECK_FALSE(listed.dump().contains(given["code"].get<std::string>()));

	// Its own person's connection goes on; the agent's ends without it asking anything
	const auto guest = osteria.guest();
	CHECK(grants(osteria, session, "POST", "/take-back", {{"place", given["place"]}}).starts_with("HTTP/1.1 200"));
	json last;
	for(json heard = agent->hear(); !heard.is_null(); heard = agent->hear()) last = heard;
	CHECK_MESSAGE(last.value("kind", "") == "signIn", last.dump());
	guest->say(call("read", 1, {{"query", "tableOrder"}}));
	CHECK(guest->hear("result")["value"]["total"] == 2800);
	HttpClient again(osteria.serving->port());
	CHECK(again.ask("POST", "/sign-in", "Content-Type: application/json\r\n", json{{"code", given["code"]}}.dump())
	          .starts_with("HTTP/1.1 401"));
}

TEST_CASE("grants served: an event stream over HTTP ends when its grant is taken back") {
	const Evening osteria;
	const json given = bodyOf(grants(osteria, osteria.owner, "POST", "", {{"to", "agent/reader"}, {"may", {"read"}}}));
	REQUIRE(given.contains("token"));
	const std::string who = "Authorization: Bearer " + given["token"].get<std::string>() + "\r\n";
	HttpClient watching(osteria.serving->port());
	watching.send(watching.request("GET", "/api/kitchenBoard", who + "Accept: text/event-stream\r\n", ""));
	CHECK(watching.readTo("\n\n").contains("text/event-stream"));
	CHECK(
	    grants(osteria, osteria.owner, "POST", "/take-back", {{"place", given["place"]}}).starts_with("HTTP/1.1 200"));
	CHECK(watching.closed());
	HttpClient late(osteria.serving->port());
	CHECK(late.ask("GET", "/api/menu", who).starts_with("HTTP/1.1 401"));
}

} // namespace affresco::serving
