/// @file
/// @brief The limits of a "connections" section (src/connections/ConnectionSpec.cpp, Connections.cpp), one refusal
/// each: literal URLs, paths and headers, how many connections and operations, the longest timeout, what a `with`
/// value may put in a path, and how many requests a second a connection sends.

#include "Headless.hpp"
#include "NetServer.hpp"

#include <affresco/affresco.hpp>
#include <affresco/format/Rules.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::test::httpResponse;
using affresco::test::LocalServer;
using affresco::test::readRequest;
using affresco::test::ThreadExecutor;

namespace {

/// @brief A screen whose connection "api" is declared as given.
/// @param api The connection.
/// @return The screen, as JSON.
json screenWith(const json& api) {
	return {{"format", "affrescoui-screen"},
	        {"version", 2},
	        {"connections", {{"api", api}}},
	        {"root", {{"type", "label"}}}};
}

/// @brief A connection with one operation, "item", at a path.
/// @param path The path.
/// @return The connection, as JSON.
json connectionAt(const std::string& path) {
	return {{"url", "https://api.example.com"}, {"operations", {{"item", {{"path", path}}}}}};
}

/// @brief Checks that a document passes.
/// @param document The document.
void passes(const json& document) {
	const affresco::format::Rules rules;
	CHECK_NOTHROW(rules.validate(document));
}

/// @brief Checks that a document is refused with a message.
/// @param document The document.
/// @param message A part of the message.
void refused(const json& document, const char* message) {
	const affresco::format::Rules rules;
	CHECK_THROWS_WITH_AS(rules.validate(document), doctest::Contains(message), affresco::DocumentError);
}

/// @brief The request lines a local server has seen, kept from its thread.
struct Seen {
	std::mutex mutex;               ///< Guards lines.
	std::vector<std::string> lines; ///< Each request's first line.

	/// @brief Keeps a request's first line.
	/// @param head The request's head.
	void add(const std::string& head) {
		const std::scoped_lock lock(mutex);
		lines.push_back(head.substr(0, head.find("\r\n")));
	}
	/// @brief The lines so far.
	/// @return A copy.
	std::vector<std::string> all() {
		const std::scoped_lock lock(mutex);
		return lines;
	}
};

/// @brief A screen with a connection to a local server: action "go" requests "item" with `{id: event.value}`, and
/// pushes each result's id and each error's code.
/// @param origin The server's origin.
/// @return The screen's text.
std::string serverScreen(const std::string& origin) {
	const json go = {{"request", "api.item"},
	                 {"with", {{"id", "{{event.value}}"}}},
	                 {"into", "state.last"},
	                 {"onDone", json::array({{{"increment", "state.done"}, {"by", 1}}})},
	                 {"onError", json::array({{{"push", "state.errors"}, {"value", "{{error}}"}}})}};
	return json{{"format", "affrescoui-screen"},
	            {"version", 2},
	            {"connections", {{"api", {{"url", origin}, {"operations", {{"item", {{"path", "/items/{id}"}}}}}}}}},
	            {"state", {{"done", 0}, {"errors", json::array()}, {"last", nullptr}}},
	            {"actions", {{"go", json::array({go})}}},
	            {"root", {{"type", "label"}, {"id", "root"}}}}
	    .dump();
}

/// @brief A screen on a headless window, connected to a local server that answers every request with `{}`.
struct Served {
	Seen seen;                                ///< The requests the server saw.
	LocalServer server;                       ///< The server.
	ThreadExecutor executor;                  ///< Runs what the calls hand back.
	ManualClock clock;                        ///< The window's clock.
	std::unique_ptr<affresco::Window> window; ///< The window.
	affresco::Screen screen;                  ///< The screen.

	/// @brief Starts the server and builds the screen.
	Served()
	    : server([this](affresco::net::tcp::Connection& connection) {
		      seen.add(readRequest(connection).head);
		      CHECK(connection.send(httpResponse("200 OK", "{}"), std::chrono::seconds{5}));
	      }),
	      window(createHeadlessWindow(200, 100, clock)),
	      screen(affresco::Screen::fromString(serverScreen(server.origin()))) {
		CHECK_FALSE(screen.network().allow(server.origin()));
		screen.setExecutor(&executor);
		screen.build(*window);
	}

	/// @brief Reads a state key.
	/// @param key Its name.
	/// @return Its value.
	[[nodiscard]] json state(const char* key) const { return json::parse(screen.stateJson())[key]; }

	/// @brief Runs "go" with a value, and waits until it ends.
	/// @param value The value of `id`.
	/// @return True if it ended in time.
	bool go(const json& value) {
		const std::size_t ended = state("done").get<std::size_t>() + state("errors").size();
		screen.runAction("go", window->root(), json{{"value", value}}.dump());
		return executor.runUntil(
		    [this, ended] { return state("done").get<std::size_t>() + state("errors").size() > ended; });
	}
};

} // namespace

TEST_CASE("connection limits: a URL is literal https or wss, or http and ws, with no query, fragment, user name or "
          "spaces, at most 2048 bytes") {
	const std::string base = "https://api.example.com/";
	passes(screenWith({{"url", base + std::string(2048 - base.size(), 'a')}}));
	passes(screenWith({{"url", "wss://api.example.com"}, {"messages", {{"say", {{"value", "hi"}}}}}}));
	passes(screenWith({{"url", "http://127.0.0.1:8080"}}));
	for(const char* url : {"ftp://api.example.com", "api.example.com", "file:///etc", "HTTPS://api.example.com"}) {
		CAPTURE(url);
		refused(screenWith({{"url", url}}), "an https:// or wss:// URL");
	}
	for(const std::string& url : {base + std::string(2049 - base.size(), 'a'), base + "?a=1", base + "#top",
	                              std::string("https://me@api.example.com"), base + "a b", base + "{{state.host}}",
	                              base + "a\nb", base + "a\rb"}) {
		CAPTURE(url.size());
		refused(screenWith({{"url", url}}), "a literal URL with no query, fragment, user name or spaces");
	}
}

TEST_CASE("connection limits: a path starts with \"/\", with no query, fragment or spaces, and {name} placeholders") {
	passes(screenWith(connectionAt("/items/{id}/parts/{part_2}")));
	for(const char* path : {"items", "", "/items?a=1", "/items#top", "/a b", "/a\nb", "/{{state.id}}"}) {
		CAPTURE(path);
		refused(screenWith(connectionAt(path)), "a path starts with");
	}
	for(const char* path : {"/items/{}", "/items/{id", "/items/{a-b}", "/items/{a.b}"}) {
		CAPTURE(path);
		refused(screenWith(connectionAt(path)), "a placeholder is {name}");
	}
}

TEST_CASE("connection limits: a header's name is an HTTP token of at most 64 bytes, never a credential or one the "
          "client sets, and its value at most 4096 bytes") {
	const auto withHeader = [](const std::string& name, const std::string& value) {
		return screenWith({{"url", "https://api.example.com"}, {"headers", {{name, value}}}});
	};
	passes(withHeader(std::string(64, 'x'), std::string(4096, 'v')));
	passes(withHeader("X-A.b_c~1!#$%&'*+^`|", "a"));
	for(const std::string& name :
	    {std::string(65, 'x'), std::string(), std::string("X Client"), std::string("X:Client"),
	     std::string("X-Client\n"), std::string("X/Client"), std::string("Clé")}) {
		CAPTURE(name);
		refused(withHeader(name, "a"), "a header name is letters, digits and -");
	}
	for(const char* name :
	    {"Authorization", "Cookie", "Host", "Content-Length", "Transfer-Encoding", "Proxy-Authorization",
	     "authorization", "COOKIE", "host", "content-length", "TRANSFER-encoding", "proxy-AUTHORIZATION"}) {
		CAPTURE(name);
		refused(withHeader(name, "a"), "can't be declared");
	}
	refused(withHeader("X-Client", std::string(4097, 'v')), "at most 4096 bytes");
	refused(withHeader("X-Client", "{{state.token}}"), "literal text on one line");
}

TEST_CASE("connection limits: at most 64 connections, and 256 operations or messages in each") {
	json connections;
	for(int i = 0; i < 64; ++i) connections["c" + std::to_string(i)] = {{"url", "https://api.example.com"}};
	json document = screenWith({{"url", "https://api.example.com"}});
	document["connections"] = connections;
	passes(document);
	document["connections"]["c64"] = {{"url", "https://api.example.com"}};
	refused(document, "at most 64 connections");

	json operations;
	json messages;
	for(int i = 0; i < 256; ++i) {
		operations["o" + std::to_string(i)] = {{"path", "/"}};
		messages["m" + std::to_string(i)] = {{"value", "hi"}};
	}
	passes(screenWith({{"url", "https://api.example.com"}, {"operations", operations}}));
	passes(screenWith({{"url", "wss://api.example.com"}, {"messages", messages}}));
	operations["o256"] = {{"path", "/"}};
	messages["m256"] = {{"value", "hi"}};
	refused(screenWith({{"url", "https://api.example.com"}, {"operations", operations}}), "at most 256");
	refused(screenWith({{"url", "wss://api.example.com"}, {"messages", messages}}), "at most 256");
}

TEST_CASE("connection limits: a timeout is from 1 millisecond to ten minutes, a connection's and an operation's") {
	const auto connectionTimeout = [](const json& timeout) {
		json api = connectionAt("/");
		api["timeout"] = timeout;
		return screenWith(api);
	};
	const auto operationTimeout = [](const json& timeout) {
		json api = connectionAt("/");
		api["operations"]["item"]["timeout"] = timeout;
		return screenWith(api);
	};
	for(const json& good : {json(1), json(600000)}) {
		passes(connectionTimeout(good));
		passes(operationTimeout(good));
	}
	for(const json& bad : {json(0), json(-1), json(600001), json(1e12), json("600")}) {
		CAPTURE(bad.dump());
		refused(connectionTimeout(bad), "a whole number from 1 to 600000");
		refused(operationTimeout(bad), "a whole number from 1 to 600000");
	}
}

TEST_CASE("connection limits: a `with` value fills one path segment, encoded, and an empty or missing one sends "
          "nothing") {
	Served served;
	REQUIRE(served.go("a/b"));
	REQUIRE(served.go("."));
	REQUIRE(served.go(".."));
	REQUIRE(served.go("x?y#z %"));
	REQUIRE(served.go(42));
	CHECK(served.state("done") == 5);
	const std::vector<std::string> expected{"GET /items/a%2Fb HTTP/1.1", "GET /items/%2E HTTP/1.1",
	                                        "GET /items/%2E%2E HTTP/1.1", "GET /items/x%3Fy%23z%20%25 HTTP/1.1",
	                                        "GET /items/42 HTTP/1.1"};
	const std::vector<std::string> seen = served.seen.all();
	REQUIRE(seen.size() == expected.size());
	for(std::size_t i = 0; i < seen.size(); ++i) CHECK(seen[i] == expected[i]); // each line, printed if it differs

	for(const json& bad : {json(""), json(nullptr), json::array({"a"}), json{{"a", 1}}}) {
		CAPTURE(bad.dump());
		REQUIRE(served.go(bad));
		const json error = served.state("errors").back();
		CHECK(error["code"] == "wrong");
		CHECK(error["message"].get<std::string>().find("has no value for {id}") != std::string::npos);
	}
	served.executor.runFor(std::chrono::milliseconds{50});
	CHECK(served.seen.all().size() == 5);
}

TEST_CASE("connection limits: a connection sends at most 50 requests a second") {
	Served served;
	for(int i = 0; i < 51; ++i) served.screen.runAction("go", served.window->root(), json{{"value", i}}.dump());
	REQUIRE(served.executor.runUntil(
	    [&served] { return served.state("done").get<std::size_t>() + served.state("errors").size() == 51; }));
	CHECK(served.state("done") == 50);
	REQUIRE(served.state("errors").size() == 1);
	CHECK(served.state("errors")[0]["message"].get<std::string>().find("at most 50 a second") != std::string::npos);
	CHECK(served.seen.all().size() == 50);

	served.clock.advance(1000.0); // a second later, it sends again
	served.window->render();
	REQUIRE(served.go(51));
	CHECK(served.state("done") == 51);
	CHECK(served.seen.all().size() == 51);
}
