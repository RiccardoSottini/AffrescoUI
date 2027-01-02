/// @file
/// The example's server over HTTP on the loopback: the binding and the listener together.

#include "ApiHarness.hpp"
#include "http_client.hpp"

#include <affresco/core/Sha256.hpp>

#include <memory>
#include <string>
#include <utility>

using namespace affresco;
using namespace affresco::server;
using namespace affresco::server::test;
using affresco::test::HttpClient;

namespace {

/// The example's server, listening.
struct Open {
	ApiRoom api;            ///< The server and its routes.
	http::ServerOptions how{///< How it listens.
	                        .listen = "127.0.0.1:0",
	                        .origins = {"https://www.osteria.example"},
	                        .sessionCookie = "sid"};
	http::Server listener{std::make_shared<const http::Router>(std::move(api.router)), how}; ///< The listener.

	/// Connects. @return A client.
	[[nodiscard]] HttpClient client() const { return HttpClient(listener.port()); }
};

/// The value of a header in an answer. @param answer The answer. @param name The header. @return It.
std::string headerOf(const std::string& answer, const std::string& name) {
	const std::size_t at = answer.find("\r\n" + name + ": ");
	if(at == std::string::npos) return "";
	const std::size_t start = at + name.size() + 4;
	return answer.substr(start, answer.find("\r\n", start) - start);
}

constexpr const char* asTable = "Authorization: Bearer table-7\r\n"; ///< Someone at table 7.

} // namespace

TEST_CASE("api: over a real connection, an order is placed, watched, resumed and paid") {
	const Open open;
	HttpClient client = open.client();
	const std::string menu = client.ask("GET", "/api/menu?course=main", asTable);
	CHECK(menu.starts_with("HTTP/1.1 200 OK"));
	CHECK(menu.contains("Carbonara"));
	const std::string known = asTable + ("If-None-Match: " + headerOf(menu, "ETag") + "\r\n");
	CHECK(client.ask("GET", "/api/menu?course=main", known).starts_with("HTTP/1.1 304"));

	HttpClient watching = open.client();
	const std::string accept = std::string(asTable) + "Accept: text/event-stream\r\n";
	watching.send(watching.request("GET", "/api/tableOrder?pull=state,total", accept));
	CHECK(watching.readTo("\r\n\r\n").contains("Content-Type: text/event-stream"));
	CHECK(watching.readTo("\n\n").starts_with("event: result\nid: "));

	const std::string placed = client.ask(
	    "POST", "/api/placeOrder", asTable + std::string("Idempotency-Key: k1\r\nContent-Type: application/json\r\n"),
	    carbonara().dump());
	CHECK(placed.starts_with("HTTP/1.1 200 OK"));
	const std::string change = watching.readTo("\n\n");
	CHECK(change.starts_with("event: change\nid: "));
	CHECK(change.contains("2800"));
	watching.close();

	const std::size_t from = change.find("id: ") + 4;
	const std::string last = change.substr(from, change.find('\n', from) - from);
	HttpClient back = open.client();
	back.send(back.request("GET", "/api/tableOrder?pull=state,total", accept + "Last-Event-ID: " + last + "\r\n"));
	CHECK(back.readTo("\r\n\r\n").starts_with("HTTP/1.1 200 OK"));

	const std::string order = json::parse(placed.substr(placed.find("\r\n\r\n")))["value"]["id"];
	const std::string body = json{{"order", order}, {"amount", 2800}}.dump();
	const std::string signedAs =
	    "X-Signature: " + sha256::keyedHex(the(open.api.secret), body) + "\r\nX-Event-Id: e1\r\n";
	CHECK(client.ask("POST", "/hooks/payments", signedAs, body).starts_with("HTTP/1.1 204"));
	CHECK(back.readTo("\n\n").contains("event: change")); // the first it is told, as nothing had changed before
}

TEST_CASE("api: a page of another website is answered when it is named, and never with the session's cookie") {
	const Open open;
	HttpClient client = open.client();
	const std::string origin = "Origin: https://www.osteria.example\r\n";
	const std::string asked =
	    client.ask("OPTIONS", "/api/placeOrder", origin + "Access-Control-Request-Method: POST\r\n");
	CHECK(headerOf(asked, "Access-Control-Allow-Origin") == "https://www.osteria.example");
	CHECK(headerOf(asked, "Access-Control-Allow-Headers").contains("idempotency-key"));
	CHECK(client.ask("GET", "/api/menu", origin + asTable).starts_with("HTTP/1.1 200"));
	CHECK(client.ask("GET", "/api/menu", origin + "Cookie: sid=table-7\r\n").starts_with("HTTP/1.1 401"));
	CHECK(client.ask("GET", "/api/menu", "Cookie: sid=table-7\r\n").starts_with("HTTP/1.1 200"));
	const std::string other = "Origin: https://elsewhere.example\r\n";
	CHECK(headerOf(client.ask("GET", "/api/menu", other + asTable), "Access-Control-Allow-Origin").empty());
	CHECK_FALSE(client
	                .ask("POST", "/api/placeOrder",
	                     other + "Cookie: sid=table-7\r\nIdempotency-Key: k1\r\nContent-Type: application/json\r\n",
	                     carbonara().dump())
	                .starts_with("HTTP/1.1 200"));
}
