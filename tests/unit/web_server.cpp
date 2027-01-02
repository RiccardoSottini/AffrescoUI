/// @file
/// Unit tests of an app served over the web (apps/server, AppServer): its first page, a page's script joined to its
/// session, and what keeps people apart: nobody sees another's session, nothing hidden leaves the server, and what a
/// session used goes with it. Everything runs on the loopback, without a window.

#include "AppServer.hpp"
#include "HistoryFiles.hpp"
#include "MainLoop.hpp"
#include "NetServer.hpp"
#include "Tcp.hpp"
#include "WebServed.hpp"

#include <affresco/core/Json.hpp>
#include <affresco/themes/Themes.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// throws, failing the test

using namespace affresco;
using namespace affresco::pages;
using namespace affresco::server;
using namespace std::chrono_literals;
using namespace affresco::test::web;

TEST_CASE("web server: the first page reads without a script, in the visitor's language, and is everybody's") {
	Served served;
	const Got page = served.get();
	CHECK(page.status == 200);
	CHECK(page.body.starts_with("<!doctype html>"));
	CHECK(page.body.contains("<title>Counter</title>"));
	CHECK(page.body.contains("Add one"));
	CHECK(page.body.contains("Count 0"));
	CHECK(page.head.contains("ETag: "));
	CHECK(page.head.contains("no-cache"));
	CHECK_FALSE(page.head.contains("Set-Cookie"));
	CHECK(served.server->sessions() == 0); // a page nobody joined runs nothing

	const Got french = served.get("/", "Accept-Language: fr-CA,fr;q=0.9\r\n");
	CHECK(french.body.contains("lang=\"fr\""));
	CHECK(french.body.contains("Ajouter un"));

	const std::size_t at = page.head.find("ETag: ") + 6;
	const std::string tag = page.head.substr(at, page.head.find("\r\n", at) - at);
	const Got again = served.get("/", "If-None-Match: " + tag + "\r\n");
	CHECK(again.status == 304);
	CHECK(again.body.empty());
}

TEST_CASE("web server: nothing in a page runs or loads but what the server wrote") {
	json screen = counter();
	screen["state"]["name"] = "</style><script>alert(1)</script>\"><img src=x onerror=alert(1)>";
	Served served(screen);
	const Got page = served.get();
	CHECK_FALSE(page.body.contains("<script>"));
	CHECK_FALSE(page.body.contains("<img"));
	CHECK_FALSE(page.body.contains(" style=\""));
	const std::size_t at = page.head.find("Content-Security-Policy: ");
	const std::string policy = page.head.substr(at, page.head.find("\r\n", at) - at);
	CHECK(policy.contains("default-src 'none'"));
	CHECK(policy.contains("frame-ancestors 'none'"));
	CHECK_FALSE(policy.contains("unsafe"));
}

TEST_CASE("web server: the page's script, its fonts and nothing else can be asked for") {
	Served served;
	const Got page = served.get();
	const std::size_t at = page.body.find("src=\"/w/") + 5;
	const std::string script = page.body.substr(at, page.body.find('"', at) - at);
	const Got live = served.get(script);
	CHECK(live.status == 200);
	CHECK(live.head.contains("text/javascript"));
	CHECK(live.head.contains("immutable"));
	for(const std::string path : {"/../app/app.json", "/f/", "/f/..", "/w/x/live.js", "/app.json", "/index.screen.json",
	                              "/people", "/%2e%2e/tokens"})
		CHECK_MESSAGE(served.get(path).status == 404, path);
}

TEST_CASE("web server: a press, typing and what comes back") {
	Served served;
	const Got first = served.get();
	Page page(served);
	REQUIRE(page.joined);
	CHECK(page.head.contains("HttpOnly"));
	CHECK(page.head.contains("SameSite=Strict"));
	page.hello(sessionOf(first.body));
	REQUIRE(page.hear([](const json& message) { return message.contains("patches"); }));
	CHECK(served.server->sessions() == 1);
	CHECK_FALSE(page.all.contains("Add one")); // the page has it: only what is different comes

	const std::uint64_t button = idOf(first.body, "Add one");
	page.act({{"kind", "press"}, {"id", button}, {"x", 5}, {"y", 5}});
	page.act({{"kind", "release"}, {"id", button}, {"x", 5}, {"y", 5}});
	CHECK(page.hearText("Count 1"));

	const std::uint64_t field = idOf(first.body, "placeholder=\"Name\"");
	page.act({{"kind", "text"}, {"id", field}, {"text", "Ada"}});
	CHECK(page.hearText("You said ADA"));
	CHECK(page.all.contains("\"done\":" + std::to_string(page.count)));
}

TEST_CASE("web server: what is done before the connection arrives in order, on the element it was done on") {
	Served served;
	const Got first = served.get();
	const std::uint64_t button = idOf(first.body, "Add one");
	Page page(served);
	page.hello(sessionOf(first.body), {{"early", 6}});
	for(int i = 0; i < 3; ++i) {
		page.act({{"kind", "press"}, {"id", button}, {"x", 5}, {"y", 5}});
		page.act({{"kind", "release"}, {"id", button}, {"x", 5}, {"y", 5}});
	}
	CHECK(page.hearText("Count 3"));
}

TEST_CASE("web server: a broken connection goes on where it was, and nothing done counts twice") {
	Served served;
	const Got first = served.get();
	const std::uint64_t button = idOf(first.body, "Add one");
	std::string session, cookie;
	{
		Page page(served);
		page.hello(sessionOf(first.body));
		REQUIRE(page.hear([](const json& message) { return message.contains("patches"); }));
		page.act({{"kind", "activate"}, {"id", button}});
		REQUIRE(page.hearText("Count 1"));
		session = page.session;
		cookie = page.cookie;
	}
	served.run(50ms);
	Page back(served, cookie);
	CHECK(back.cookie.empty()); // it has one
	back.hello(session, {{"got", 1}});
	back.act({{"kind", "activate"}, {"id", button}}); // the first one again, as a script does that wasn't told
	back.act({{"kind", "activate"}, {"id", button}});
	CHECK(back.hearText("Count 2"));
	served.run(100ms);
	CHECK_FALSE(back.all.contains("Count 3"));
	CHECK(served.server->sessions() == 1);
}

TEST_CASE("web server: nobody gets another's session") {
	Served served;
	const Got first = served.get();
	const std::uint64_t field = idOf(first.body, "placeholder=\"Name\"");
	Page ada(served);
	ada.hello(sessionOf(first.body));
	REQUIRE(ada.hear([](const json& message) { return message.contains("patches"); }));
	ada.act({{"kind", "text"}, {"id", field}, {"text", "private words"}});
	REQUIRE(ada.hearText("PRIVATE WORDS"));

	Page stranger(served); // another browser, that knows the session's name
	CHECK(stranger.cookie != ada.cookie);
	stranger.hello(ada.session, {{"got", 1}});
	REQUIRE(stranger.hear([](const json& message) { return message.contains("tree"); }));
	CHECK(stranger.session != ada.session);
	CHECK_FALSE(stranger.all.contains("PRIVATE"));
	CHECK_FALSE(stranger.all.contains("private words"));
	CHECK(served.server->sessions() == 2);
	CHECK_FALSE(served.get().body.contains("private words"));
	ada.act({{"kind", "text"}, {"id", field}, {"text", "still mine"}});
	CHECK(ada.hearText("STILL MINE"));
	served.run(100ms);
	CHECK_FALSE(stranger.all.contains("STILL"));
}

TEST_CASE("web server: another site can't open the connection, nor another name lead to the server") {
	Served served;
	const Page elsewhere(served, {}, "https://elsewhere.example");
	CHECK_FALSE(elsewhere.joined);
	const Page none(served, {}, "null");
	CHECK_FALSE(none.joined);
	auto answer = std::async(std::launch::async, [&served] {
		const auto connection = net::tcp::Connection::open("127.0.0.1", served.server->port());
		std::string received;
		if(connection->send("GET / HTTP/1.1\r\nHost: rebound.example\r\nConnection: close\r\n\r\n", 5s))
			while(connection->receive(received, 10s) == net::tcp::Received::Data) {
			}
		return received;
	});
	REQUIRE(served.until([&answer] { return answer.wait_for(0s) == std::future_status::ready; }));
	const std::string refused = answer.get();
	CHECK(refused.starts_with("HTTP/1.1 4"));
	CHECK_FALSE(refused.contains("Counter"));
}

TEST_CASE("web server: what the app hides never leaves the server") {
	Served served;
	const Got first = served.get();
	static_cast<void>(served.get("/", "Accept-Language: fr\r\nUser-Agent: Mobile\r\n"));
	Page page(served);
	page.hello(sessionOf(first.body));
	REQUIRE(page.hear([](const json& message) { return message.contains("patches"); }));
	page.say("l"); // everything again
	REQUIRE(page.hear([](const json& message) { return message.contains("tree"); }));
	// Every id there could be, though the page has few: none reaches what isn't shown
	for(std::uint64_t id = 0; id < 200; ++id) {
		page.act({{"kind", "activate"}, {"id", id}});
		page.act({{"kind", "text"}, {"id", id}, {"text", "x"}});
	}
	REQUIRE(page.hear([&page](const json& message) { return message.value("done", 0) == page.count; }));
	CHECK_FALSE(served.seen.contains(secret));
	CHECK(served.seen.contains("Count"));
}

TEST_CASE("web server: what a connection sends and answers, and a service, stay on the server") {
	std::atomic<int> asked = 0;
	const affresco::test::LocalServer records([&asked](net::tcp::Connection& connection) {
		const auto request = affresco::test::readRequest(connection);
		if(request.head.empty()) return;      // a session that ended gave its call up before it was sent
		CHECK(request.head.contains(secret)); // the app's own key goes where the operator said
		++asked;
		CHECK(connection.send(
		    affresco::test::httpResponse("200 OK", R"({"name": "Known name", "salary": "hunter2-the-secret"})"), 5s));
	});
	json screen = counter();
	screen["connections"] = {{"api",
	                          {{"url", records.origin()},
	                           {"headers", {{"X-Key", secret}}},
	                           {"operations", {{"read", {{"path", "/who"}}}}}}}};
	screen["state"]["who"] = nullptr;
	screen["state"]["ran"] = "nothing";
	json steps = json::array({{{"invoke", "shell.run"},
	                           {"with", {{"command", json::array({"echo", secret})}}},
	                           {"into", "state.ran"},
	                           {"onError", json::array({{{"set", "state.ran"}, {"to", "refused"}}})}}});
	steps.push_back({{"request", "api.read"}, {"into", "state.who"}, {"onError", json::array()}});
	screen["onLoad"] = steps;
	screen["root"]["children"][0]["children"].push_back(
	    {{"type", "label"}, {"width", 300}, {"height", 20}, {"text", "Who {{state.who ? state.who.name : '-'}}"}});
	screen["root"]["children"][0]["children"].push_back(
	    {{"type", "label"}, {"width", 300}, {"height", 20}, {"text", "Ran {{state.ran}}"}});

	const auto visit = [&](bool granted) {
		Served served(screen, {{"public", true}}, [&](AppServerOptions& options) {
			if(granted) options.app.network = {records.origin()};
		});
		const Got first = served.get();
		CHECK(first.head.contains("no-store") == granted); // one made with a connection is nobody else's
		Page page(served);
		page.hello(sessionOf(first.body));
		if(granted) CHECK((first.body.contains("Known name") || page.hearText("Known name")));
		page.say("l");
		REQUIRE(page.hear([](const json& message) { return message.contains("tree"); }));
		served.run(200ms);
		CHECK(page.all.contains("Known name") == granted);
		CHECK(page.hearText("refused"));
		CHECK_FALSE(served.seen.contains(secret));
		CHECK_FALSE(served.seen.contains(records.origin()));
	};
	visit(false);
	CHECK(asked == 0);
	visit(true);
	CHECK(asked > 0);
}

TEST_CASE("web server: what isn't the page's own script is shown the door") {
	Served served;
	std::vector<std::unique_ptr<Page>> pages;
	for(const std::string message : {"hello", R"(i1 {"kind":"accept"})", "h[]", ""})
		pages.emplace_back(std::make_unique<Page>(served))->say(message);
	for(const auto& page : pages) CHECK(served.until([&page] { return page->closed(); }));
	const Got first = served.get();
	Page page(served);
	page.hello(sessionOf(first.body));
	REQUIRE(page.hear([](const json& message) { return message.contains("patches"); }));
	page.say("i1 nonsense");
	static_cast<void>(page.hear([&page](const json&) { return !page.end.empty(); }));
	CHECK(page.end == "ended");
}

TEST_CASE("web server: an app that isn't public asks who it is, and keeps each person's own") {
	Served served(counter(), nullptr);
	const Got asked = served.get();
	CHECK(asked.body.contains("type=\"password\""));
	CHECK_FALSE(asked.body.contains("Count 0"));
	CHECK(asked.head.contains("no-store"));
	const Page outside(served);
	CHECK_FALSE(outside.joined);
	CHECK(served.get("/sign-in", {}, "token=wrong").status == 403);

	const Got in = served.get("/sign-in", {}, "token=token-ada");
	CHECK(in.status == 303);
	REQUIRE_FALSE(in.cookies.empty());
	CHECK(in.head.contains("HttpOnly"));
	const std::string cookies = "Cookie: " + in.cookies + "\r\n";
	const Got first = served.get("/", cookies);
	CHECK(first.body.contains("Count 0"));
	CHECK(first.head.contains("no-store"));
	CHECK_FALSE(first.head.contains("ETag"));

	Page page(served, in.cookies);
	REQUIRE(page.joined);
	page.hello(sessionOf(first.body));
	REQUIRE(page.hear([](const json& message) { return message.contains("patches"); }));
	page.act({{"kind", "activate"}, {"id", idOf(first.body, "Add one")}});
	REQUIRE(page.hearText("Count 1"));

	// Another person has another session; the same one, elsewhere, has this one
	const Got other = served.get("/sign-in", {}, "token=token-bob");
	CHECK(served.get("/", "Cookie: " + other.cookies + "\r\n").body.contains("Count 0"));
	const Got elsewhere = served.get("/sign-in", {}, "token=token-ada");
	CHECK(served.get("/", "Cookie: " + elsewhere.cookies + "\r\n").body.contains("Count 1"));

	CHECK(served.get("/sign-out", cookies, "").status == 303);
	CHECK(served.get("/", cookies).body.contains("type=\"password\""));
	static_cast<void>(page.hear([&page](const json&) { return !page.end.empty(); }));
	CHECK(page.end == "ended");
}

TEST_CASE("web server: a session that ends takes everything it had with it") {
	json screen = counter();
	screen["root"]["every"] = {{"ms", 20},
	                           {"do", json::array({{{"set", "state.ticks"}, {"to", "{{state.ticks + 1}}"}}})}};
	Served served(screen, {{"public", true}}, [](AppServerOptions& options) { options.limits.visitorTime = 0s; });
	const Got first = served.get();
	const std::size_t files = served.server->files();
	{
		Page page(served);
		page.hello(sessionOf(first.body));
		REQUIRE(page.hear([](const json& message) { return message.contains("patches"); }));
		CHECK(served.server->sessions() == 1);
	}
	CHECK(served.until([&served] { return served.server->sessions() == 0; }));
	CHECK(served.server->files() == files);
	served.run(50ms);
	CHECK(served.server->wait() >= 1s); // no timer of it is left
}

TEST_CASE("web server: one address can't have every session, nor have pages made without end") {
	json screen = counter();
	screen["models"] = {
	    {"note", {{"fields", {{"text", {{"type", "string"}}}}}}}}; // records: a page of its own for each
	Served served(screen, {{"public", true}}, [](AppServerOptions& options) {
		options.limits.sessionsEach = 3;
		options.limits.pageBurst = 6;
		options.limits.pagesPerSecond = 0.001;
	});
	std::vector<int> answers;
	answers.reserve(8);
	for(int i = 0; i < 8; ++i) answers.push_back(served.get().status);
	CHECK(std::ranges::count(answers, 200) == 6);
	CHECK(std::ranges::count(answers, 429) == 2);
	CHECK(served.server->sessions() == 3);
	CHECK(served.get().head.contains("no-store"));
}

TEST_CASE("web server: a static app is one page, for wide displays and for phones, with no script") {
	Served served(counter(), {{"public", true}, {"render", "static"}});
	const Got page = served.get();
	CHECK(page.status == 200);
	CHECK_FALSE(page.body.contains("<script"));
	CHECK(page.body.contains("data-narrow"));
	CHECK(page.body.contains("Count 0"));
	const Page live(served);
	CHECK_FALSE(live.joined);
	CHECK(served.server->sessions() == 0);
}

// NOLINTEND(bugprone-unchecked-optional-access)
