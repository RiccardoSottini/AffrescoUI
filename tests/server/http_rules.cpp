/// @file
/// What decides without a socket: routes, who may ask, answers and what they may say, cookies and events.

#include "Gate.hpp"

#include <affresco/http/Answer.hpp>
#include <affresco/http/Router.hpp>
#include <affresco/http/Server.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::http {
namespace {

/// A route that answers its own path.
/// @param method Its method.
/// @param path Its path.
/// @return It.
Route routeOf(std::string method, const std::string& path) {
	return {.method = std::move(method), .path = path, .handler = [text = path](const Call&) {
		        return textAnswer(200, "text/plain", text);
	        }};
}

/// A request.
/// @param method Its method.
/// @param path Its path.
/// @param headers Its headers.
/// @return It.
Request requestOf(std::string method, std::string path, std::vector<Header> headers = {}) {
	return {
	    .method = std::move(method), .path = std::move(path), .host = "app.example.com", .headers = std::move(headers)};
}

TEST_CASE("http router: exact beats a parameter, and that beats the rest") {
	Router router;
	for(const std::string path : {"/files/{path...}", "/api/{name}", "/api/orders", "/api/{name}/lines/{line}", "/"})
		router.add(routeOf("GET", path));
	router.add(routeOf("POST", "/api/{name}"));
	const auto pathOf = [&router](std::string_view path) {
		const Router::Match match = router.match("GET", path);
		return match.route != nullptr ? match.route->path : std::string();
	};
	CHECK(pathOf("/") == "/");
	CHECK(pathOf("/api/orders") == "/api/orders");
	CHECK(pathOf("/api/other") == "/api/{name}");
	CHECK(pathOf("/api/") == "");
	CHECK(pathOf("/api") == "");
	CHECK(pathOf("/api/orders/") == "");
	CHECK(pathOf("/files/a/b") == "/files/{path...}");
	const Router::Match lines = router.match("HEAD", "/api/a%20b/lines/7");
	REQUIRE(lines.route != nullptr);
	CHECK(lines.parameters.at("name") == "a b");
	CHECK(lines.parameters.at("line") == "7");
	CHECK(router.match("GET", "/files/a/b").parameters.at("path") == "a/b");
	CHECK(router.match("GET", "/api/%zz").malformed);
	CHECK(router.match("GET", "/api/%ff").malformed); // not UTF-8
	const Router::Match other = router.match("DELETE", "/api/x");
	CHECK(other.route == nullptr);
	CHECK(other.allowed == std::vector<std::string>{"GET", "HEAD", "OPTIONS", "POST"});
	// The written path wins even where only the pattern takes the method: the caller learns so
	CHECK(router.match("POST", "/api/orders").route != nullptr);
	CHECK(router.match("GET", "/nowhere").allowed.empty());
}

TEST_CASE("http router: what a route may not be") {
	Router router;
	router.add(routeOf("GET", "/a/{b}"));
	CHECK_THROWS_AS(router.add(routeOf("GET", "/a/{b}")), std::invalid_argument);
	CHECK_THROWS_AS(router.add(routeOf("GET", "/a/{c}")), std::invalid_argument); // the same place
	for(const std::string path : {"", "a", "/a b", "/{", "/{}", "/{a...}/b", "/a?b", "/{a}/{a}"})
		CHECK_THROWS_AS_MESSAGE(router.add(routeOf("GET", path)), std::invalid_argument, path);
	CHECK_THROWS_AS(router.add(routeOf("BREW", "/pot")), std::invalid_argument);
	CHECK_THROWS_AS(router.add({.path = "/nothing"}), std::invalid_argument);
	Route reader = routeOf("GET", "/reads");
	reader.headers = {"authorization"};
	CHECK_THROWS_AS(router.add(reader), std::invalid_argument);
	reader.engine = true;
	CHECK_NOTHROW(router.add(reader));
}

TEST_CASE("http gate: only what a route declares reaches its handler") {
	const Gate gate({.entry = {.url = "https://app.example.com"}, .sessionCookie = "sid"}, 1);
	Request request =
	    requestOf("POST", "/hook", {{"x-signature", "s"}, {"x-other", "o"}, {"cookie", "sid=1; theme=dark; more=x"}});
	Route route = routeOf("POST", "/hook");
	route.headers = {"x-signature", "x-missing"};
	route.cookies = {"theme", "sid"};
	Router::Match match{.route = &route};
	const Call call = gate.callOf(request, match, {});
	CHECK(call.headers.size() == 1);
	CHECK(call.headers.at("x-signature") == "s");
	CHECK(call.cookies.size() == 1); // the session is the engine's
	CHECK(call.cookies.at("theme") == "dark");
	CHECK(gate.cookieFault({{.name = "sid"}}, route));
	route.engine = true;
	CHECK_FALSE(gate.cookieFault({{.name = "sid"}}, route));
	CHECK(gate.callOf(request, match, {}).cookies.at("sid") == "1");
	CHECK(cookieNamed("a=1; a=2", "a").empty()); // somebody else set one of them
}

TEST_CASE("http gate: forwarded addresses are the entry's to say") {
	const Gate gate({.entry = {.url = "https://app.example.com", .from = {"10.0.0.0/8", "fd00::/8"}, .hops = 2}}, 1);
	const auto from = [&gate](const std::string& address, std::vector<Header> headers) {
		return gate.clientOf(address, requestOf("GET", "/", std::move(headers))).address;
	};
	CHECK(from("10.1.2.3", {{"x-forwarded-for", "6.6.6.6, 1.2.3.4, 10.0.0.9"}}) == "1.2.3.4");
	CHECK(from("10.1.2.3", {{"x-forwarded-for", "6.6.6.6, 1.2.3.4"}, {"x-forwarded-for", "10.0.0.9"}}) == "1.2.3.4");
	CHECK(from("10.1.2.3", {{"x-forwarded-for", "1.2.3.4:5678, 10.0.0.9"}}) == "1.2.3.4");
	CHECK(from("::ffff:10.1.2.3", {{"x-forwarded-for", "1.2.3.4, 10.0.0.9"}}) == "1.2.3.4");
	CHECK(from("10.1.2.3", {{"x-forwarded-for", "nonsense, 10.0.0.9"}}) == "10.1.2.3");
	CHECK(from("10.1.2.3", {{"x-forwarded-for", "10.0.0.9"}}) == "10.1.2.3"); // it didn't come through both
	CHECK(from("11.1.2.3", {{"x-forwarded-for", "1.2.3.4, 10.0.0.9"}}) == "11.1.2.3");
	// An IPv6 network is one client, whichever of its addresses it uses
	const std::string one = from("fd00::1", {{"x-forwarded-for", "2001:db8:1:2::3, fd00::2"}});
	CHECK(one == from("fd00::1", {{"x-forwarded-for", "[2001:db8:1:2:ffff::9]:443, fd00::2"}}));
	CHECK(one != from("fd00::1", {{"x-forwarded-for", "2001:db8:1:3::3, fd00::2"}}));
	for(const std::string bad : {"", "10.0.0.0/33", "10.0.0.0/", "x", "10.0.0.0/-1"})
		CHECK_THROWS_AS_MESSAGE(Gate({.entry = {.from = {bad}}}, 1), std::runtime_error, bad);
}

TEST_CASE("http gate: pages of other websites") {
	const Gate gate({.entry = {.url = "https://app.example.com"},
	                 .hosts = {"api.example.com"},
	                 .origins = {"https://www.example.com"},
	                 .sessionCookie = "sid"},
	                1);
	const Header own{.name = "origin", .value = "https://app.example.com"};
	const Header listed{.name = "origin", .value = "https://www.example.com"};
	const Header other{.name = "origin", .value = "https://evil.example"};
	const Header nothing{.name = "origin", .value = "null"};
	const Header session{.name = "cookie", .value = "sid=1"};
	Route route = routeOf("POST", "/a");
	const auto admits = [&](std::vector<Header> headers) {
		return gate.admits(requestOf("POST", "/a", std::move(headers)), route);
	};
	CHECK(gate.isHost("api.example.com"));
	CHECK_FALSE(gate.isHost("evil.example"));
	CHECK(admits({}));              // a program
	CHECK_FALSE(admits({session})); // a browser that says no origin, with a session
	CHECK(admits({own, session}));
	CHECK(admits({listed, session})); // it goes on without the session
	CHECK_FALSE(admits({other}));
	CHECK_FALSE(admits({nothing}));
	route.sameOrigin = true;
	CHECK(admits({own}));
	CHECK_FALSE(admits({}));
	CHECK_FALSE(admits({listed}));

	route = routeOf("GET", "/a");
	route.engine = true;
	route.cookies = {"sid"};
	Router::Match match{.route = &route};
	Request foreign = requestOf("GET", "/a", {listed, session});
	CHECK(gate.callOf(foreign, match, {}).cookies.empty());

	const auto allowsOrigin = [](const std::vector<Header>& headers) {
		return std::ranges::any_of(headers, [](const Header& header) {
			return header.name == "Access-Control-Allow-Origin" && header.value == "https://www.example.com";
		});
	};
	CHECK(allowsOrigin(gate.crossHeaders(foreign)));
	CHECK_FALSE(allowsOrigin(gate.crossHeaders(requestOf("GET", "/a", {other}))));
	for(const std::string bad : {"www.example.com", "http://www.example.com", "https://www.example.com/", "*"})
		CHECK_THROWS_AS_MESSAGE(Gate({.origins = {bad}}, 1), std::runtime_error, bad);
}

TEST_CASE("http answers: what a program may say") {
	const auto fault = [](Header header) { return answerFault({.headers = {std::move(header)}}).has_value(); };
	CHECK_FALSE(fault({"X-Total", "3"}));
	CHECK(fault({"X-Total", "3\r\nSet-Cookie: a=b"}));
	CHECK(fault({"X-Total", "3\n"}));
	CHECK(fault({"X Total", "3"}));
	for(const std::string name :
	    {"content-length", "Transfer-Encoding", "Set-Cookie", "X-Frame-Options", "Content-Security-Policy",
	     "x-content-type-options", "Strict-Transport-Security", "Access-Control-Allow-Origin", "Connection"})
		CHECK_MESSAGE(fault({name, "x"}), name);
	CHECK(answerFault({.type = "text/html\r\n"}));
	CHECK(answerFault({.status = 99}));
	CHECK(answerFault({.tag = "x"}));
	CHECK(answerFault({.cookies = {{.name = "a", .value = "b; Domain=x"}}}));
	CHECK(answerFault({.cookies = {{.name = "a=b", .value = "c"}}}));

	const std::string head = answerHead(textAnswer(200, "text/plain", "hello"), {.secure = true});
	CHECK(head.starts_with("HTTP/1.1 200 OK\r\n"));
	CHECK(head.ends_with("\r\n\r\n"));
	for(const std::string_view line :
	    {"Content-Length: 5\r\n", "X-Content-Type-Options: nosniff\r\n", "Content-Security-Policy: default-src 'none'",
	     "X-Frame-Options: DENY\r\n", "Referrer-Policy: no-referrer\r\n", "Cache-Control: no-store\r\n"})
		CHECK_MESSAGE(head.contains(line), line);
}

TEST_CASE("http answers: cookies and events") {
	using namespace std::chrono_literals;
	CHECK(cookieText({.name = "sid", .value = "abc"}, false) == "sid=abc; Path=/; HttpOnly; SameSite=Lax");
	CHECK(cookieText({.name = "sid", .value = "abc", .keep = 60s, .sameSite = Cookie::SameSite::Strict}, true) ==
	      "sid=abc; Path=/; HttpOnly; SameSite=Strict; Secure; Max-Age=60");
	CHECK(eventText({.data = "one\ntwo\r\nthree\rfour", .id = "7", .name = "changed"}) ==
	      "event: changed\nid: 7\ndata: one\ndata: two\ndata: three\ndata: four\n\n");
	CHECK(eventText({}) == "data: \n\n");
	CHECK(eventText({.data = "x", .id = "7\ndata: more"}).empty());
	CHECK(matchesTag("\"a\", W/\"b\"", "\"b\""));
	CHECK(matchesTag("*", "\"b\""));
	CHECK_FALSE(matchesTag("\"a\"", "\"b\""));
	CHECK_FALSE(matchesTag("", ""));
	CHECK(queryField("a=1&b=x%20y+z", "b") == "x y z");
	CHECK_FALSE(queryField("a=1&b=%2", "b").has_value());
}

} // namespace
} // namespace affresco::http
