/// @file
/// The live binding on a real loopback WebSocket, with everything a server is served with: Osteria's guest and kitchen,
/// the exchange of RFC 0009 (rfcs/prototypes/0009-client-server/osteria/wire/order.jsonl).

#include "Osteria.hpp"
#include "Served.hpp"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <random>

#ifndef _WIN32
#include <sys/resource.h>
#endif

namespace affresco::serving {

namespace {

using test::call;
using test::Evening;
using test::HttpClient;
using test::Someone;

/// What a table watches of its order. @return It.
json orderPull() { return json::parse(R"(["state","total",{"lines":["count","state",{"dish":["name","price"]}]}])"); }

} // namespace

TEST_CASE("live: a table orders, the kitchen cooks, and the table is told of each step") {
	const Evening osteria;
	Someone guest(osteria.serving->port(), {{"code", osteria.code}});
	const json welcome = guest.hear("welcome");
	CHECK(welcome["viewer"] == json{{"id", "table-7"}, {"roles", {"guest"}}, {"table", 7}});
	const std::string session = welcome["session"];

	guest.say(call("watch", 1, {{"query", "menu"}, {"with", {{"course", "main"}}}}));
	const json menu = guest.hear("result");
	CHECK(menu["value"].size() == 2);
	guest.say(call("watch", 2, {{"query", "tableOrder"}, {"pull", orderPull()}}));
	CHECK(guest.hear("result")["value"].is_null());
	guest.say(call("watch", 3, {{"topic", "lineReady"}}));

	guest.say(call("run", 4, {{"command", "placeOrder"}, {"key", "k1"}, {"with", server::test::carbonara()}}));
	const json done = guest.hear("done");
	CHECK(done["id"] == 4);
	CHECK(done["value"]["total"] == 2800);
	CHECK(done["undo"].is_string());
	json change = guest.hear("change");
	CHECK(change["id"] == 2);
	CHECK(change["version"] == done["version"]);
	REQUIRE(change["patch"].size() == 1);
	CHECK(change["patch"][0]["op"] == "replace");
	CHECK(change["patch"][0]["path"] == "");
	const json order = change["patch"][0]["value"]; // what was pulled, and each record's id
	CHECK(order["id"] == done["value"]["id"]);
	CHECK(order["total"] == 2800);
	REQUIRE(order["lines"].size() == 1);
	CHECK(order["lines"][0]["state"] == "waiting");
	CHECK(order["lines"][0]["dish"] == json{{"id", "dish_carbonara"}, {"name", "Carbonara"}, {"price", 1400}});
	CHECK_FALSE(order.contains("placedAt"));

	const auto kitchen = osteria.kitchen();
	kitchen->say(call("read", 1, {{"query", "kitchenBoard"}, {"pull", {"id", "state"}}}));
	const std::string line = kitchen->hear("result")["value"][0]["id"];
	kitchen->say(call("run", 2, {{"command", "moveLine"}, {"key", "m2"}, {"with", {{"line", line}}}}));
	(void)kitchen->hear("done");
	CHECK(guest.hear("change")["patch"].dump() == R"([{"op":"replace","path":"/lines/0/state","value":"cooking"}])");
	kitchen->say(call("run", 3, {{"command", "moveLine"}, {"key", "m3"}, {"with", {{"line", line}}}}));
	(void)kitchen->hear("done");
	change = guest.hear("change");
	CHECK(change["patch"].dump() == R"([{"op":"replace","path":"/lines/0/state","value":"ready"}])");
	const json event = guest.hear("event");
	CHECK(event["id"] == 3);
	CHECK(event["topic"] == "lineReady");
	CHECK(event["value"]["table"] == 7);

	guest.say(call("read", 5, {{"node", "order_8c2"}}));
	const json missing = guest.hear("refused");
	CHECK(missing["kind"] == "missing");
	const json dessert = {{"lines", json::array({{{"dish", "dish_tiramisu"}, {"count", 1}}})}};
	guest.say(call("run", 6, {{"command", "placeOrder"}, {"key", "k2"}, {"with", dessert}}));
	const json oversold = guest.hear("refused");
	CHECK(oversold["kind"] == "rule");
	CHECK(oversold["rule"] == "neverOversell");
	CHECK(oversold["instead"]["query"] == "menu");

	// The connection is cut, the kitchen goes on, and the table comes back with what it last saw.
	guest.client().close();
	kitchen->say(call("run", 4, {{"command", "moveLine"}, {"key", "m4"}, {"with", {{"line", line}}}}));
	(void)kitchen->hear("done");
	const auto back = osteria.welcomed({{"session", session}});
	back->say(call("watch", 2, {{"query", "tableOrder"}, {"pull", orderPull()}, {"since", change["version"]}}));
	const json since = back->hear("result");
	CHECK(since["value"]["lines"][0]["state"] == "served");
	back->say(call("watch", 7, {{"query", "tableOrder"}, {"pull", orderPull()}, {"since", since["version"]}}));
	CHECK(back->hear("change")["patch"].empty());
}

TEST_CASE("live: a run sent again with its key is done once, on another connection too") {
	const Evening osteria;
	const auto guest = osteria.guest();
	const json place = call("run", 1, {{"command", "placeOrder"}, {"key", "k1"}, {"with", server::test::carbonara()}});
	guest->say(place);
	const json first = guest->hear("done");
	const auto again = osteria.guest();
	again->say(place);
	const json second = again->hear("done");
	CHECK(second["value"] == first["value"]);
	CHECK(second["version"] == first["version"]);
}

TEST_CASE("live: a run is undone with what it gave") {
	const Evening osteria;
	const auto guest = osteria.guest();
	guest->say(call("run", 1, {{"command", "placeOrder"}, {"key", "k1"}, {"with", server::test::carbonara()}}));
	const json done = guest->hear("done");
	guest->say(call("undo", 2, {{"undo", done["undo"]}, {"key", "u1"}}));
	(void)guest->hear("done");
	guest->say(call("read", 3, {{"query", "tableOrder"}}));
	CHECK(guest->hear("result")["value"].is_null());
}

TEST_CASE("live: the verbs nothing does yet are refused by their name") {
	const Evening osteria;
	const auto guest = osteria.guest();
	guest->say(call("ask", 1, {{"words", "Can we split the bill?"}}));
	const json asked = guest->hear("refused");
	CHECK(asked["id"] == 1);
	CHECK(asked["message"].get<std::string>().contains("ask"));
	guest->say(call("propose", 2, {{"revision", json::object()}}));
	CHECK(guest->hear("refused")["message"].get<std::string>().contains("propose"));
	guest->say(call("decide", 3, {{"proposal", "p1"}, {"decision", "accept"}}));
	CHECK(guest->hear("refused")["message"].get<std::string>().contains("decide"));
}

TEST_CASE("live: signing out ends every watch of the session at once, and the kitchen's roles are the records'") {
	const Evening osteria;
	Someone here(osteria.serving->port(), {{"code", osteria.code}});
	const std::string session = here.hear("welcome")["session"];
	const auto there = osteria.welcomed({{"session", session}});
	there->say(call("watch", 1, {{"query", "tableOrder"}}));
	(void)there->hear("result");
	here.say({{"type", "signOut"}});
	CHECK(there->hear("refused")["kind"] == "signIn");
	Someone late(osteria.serving->port(), {{"session", session}});
	CHECK(late.hear("refused")["kind"] == "signIn");
	Someone wrong(osteria.serving->port(), {{"code", "a guess"}});
	CHECK(wrong.hear("refused")["kind"] == "signIn");
}

TEST_CASE("live: a page signs in for a cookie, is never given a session it could read, and signing out ends it") {
	const Evening osteria;
	const std::uint16_t port = osteria.serving->port();
	const std::string origin = "Origin: http://127.0.0.1:" + std::to_string(port) + "\r\n";
	const std::string typed = "Content-Type: application/json\r\n";
	HttpClient page(port);
	const std::string in = page.ask("POST", "/sign-in", origin + typed, json{{"code", osteria.code}}.dump());
	REQUIRE(in.contains(" 200 "));
	CHECK(in.contains("HttpOnly"));
	const std::size_t at = in.find("affrescoui_session=");
	REQUIRE(at != std::string::npos);
	const std::string cookie = in.substr(at, in.find(';', at) - at);
	CHECK_FALSE(in.substr(in.find("\r\n\r\n")).contains(cookie.substr(cookie.find('=') + 1)));

	const auto live = [&](const std::string& from) {
		auto client = std::make_unique<HttpClient>(port);
		const std::string answer = client->upgrade("/live", from + "Cookie: " + cookie + "\r\n");
		if(!answer.contains(" 101 ")) client.reset();
		return client;
	};
	const auto hear = [](HttpClient& client) {
		const auto event = client.next();
		return event && event->kind == net::FrameEvent::Kind::Message ? json::parse(event->data) : json();
	};
	const std::string hello = R"({"type":"hello","protocol":1,"client":"guest"})";
	const auto mine = live(origin);
	REQUIRE(mine);
	REQUIRE(mine->frame(net::Opcode::Text, hello));
	const json welcome = hear(*mine);
	CHECK(welcome["type"] == "welcome");
	CHECK_FALSE(welcome.contains("session"));

	// Another website's page: it isn't let in, or not as this person
	if(const auto theirs = live("Origin: https://elsewhere.example\r\n")) {
		REQUIRE(theirs->frame(net::Opcode::Text, hello));
		CHECK(hear(*theirs)["type"] != "welcome");
	}

	const std::string signedIn = origin + typed + "Cookie: " + cookie + "\r\n";
	CHECK(page.ask("POST", "/sign-out", signedIn, "{}").contains(" 20"));
	CHECK(hear(*mine)["kind"] == "signIn");
}

TEST_CASE("live: a client that asks and never reads is cut, and nobody else waits for it") {
	http::Limits limits;
	limits.queuedBytes = std::size_t{256} << 10;
	const Evening osteria(limits);
	const auto slow = osteria.guest();
	const auto other = osteria.guest();
	// Each answer is small, so it asks until what waits for it is more than a socket holds.
	bool cut = false;
	const auto end = std::chrono::steady_clock::now() + affresco::test::patience;
	for(int i = 0; !cut && std::chrono::steady_clock::now() < end; ++i)
		cut = !slow->client().frame(net::Opcode::Text, call("read", i, {{"query", "menu"}}).dump());
	CHECK(cut);
	other->say(call("read", 1, {{"query", "menu"}}));
	CHECK(other->hear("result")["value"].size() == 3);
}

TEST_CASE("live: a thousand watch, and one order tells them all") {
	constexpr std::size_t count = 1000;
#ifndef _WIN32
	rlimit files{};
	REQUIRE(getrlimit(RLIMIT_NOFILE, &files) == 0);
	files.rlim_cur = std::min<rlim_t>(files.rlim_max, 4096);
	if(files.rlim_cur < 4096 || setrlimit(RLIMIT_NOFILE, &files) != 0) {
		MESSAGE("this machine doesn't let a program open enough sockets: not tried");
		return;
	}
#endif
	http::Limits limits;
	limits.connectionsEach = count * 2;
	limits.requestBurst = static_cast<double>(count) * 2;
	limits.heartbeat = std::chrono::minutes(10); // nobody here answers a ping while the others arrive
	const Evening osteria(limits);
	std::vector<std::unique_ptr<Someone>> watching;
	watching.reserve(count);
	for(std::size_t i = 0; i < count; ++i) {
		watching.push_back(osteria.kitchen());
		watching.back()->say(call("watch", 1, {{"query", "kitchenBoard"}}));
		(void)watching.back()->hear("result");
	}
	const auto guest = osteria.guest();
	const auto began = std::chrono::steady_clock::now();
	guest->say(call("run", 1, {{"command", "placeOrder"}, {"key", "k1"}, {"with", server::test::carbonara()}}));
	(void)guest->hear("done");
	const auto answered = std::chrono::steady_clock::now();
	for(const auto& one : watching) CHECK(one->hear("change")["patch"].size() == 1);
	const auto told = std::chrono::steady_clock::now();
	const auto ms = [&](auto at) { return std::chrono::duration_cast<std::chrono::milliseconds>(at - began).count(); };
	MESSAGE("answered after " << ms(answered) << " ms, all told after " << ms(told) << " ms");
}

TEST_CASE("live: a server that stops tells its clients to go elsewhere, and closes them") {
	const Evening osteria;
	const auto guest = osteria.guest();
	CHECK(osteria.serving->stop());
	(void)guest->hear("moving");
	CHECK(guest->hear().is_null());
}

} // namespace affresco::serving
