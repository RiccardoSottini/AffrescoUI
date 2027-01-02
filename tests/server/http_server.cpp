/// @file
/// The listener on the loopback: requests, their answers, limits and the end.

#include "http_client.hpp"

#include <affresco/http/Router.hpp>
#include <affresco/http/Server.hpp>

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace affresco::http {
namespace {

using namespace std::chrono_literals;
using test::HttpClient;

/// The routes of these tests.
/// @return They.
std::shared_ptr<Router> routes() {
	const auto router = std::make_shared<Router>();
	router->add({.path = "/hello/{name}", .handler = [](const Call& call) {
		             Answer answer = textAnswer(200, "text/plain", "hello " + call.parameters.at("name"));
		             answer.tag = "\"v1\"";
		             return answer;
	             }});
	router->add({.method = "POST", .path = "/echo", .bodyBytes = 1000, .handler = [](const Call& call) {
		             return textAnswer(201, "text/plain", call.body);
	             }});
	router->add({.path = "/throws", .handler = [](const Call&) -> Answer { throw std::runtime_error("secret"); }});
	router->add({.path = "/splits", .handler = [](const Call&) {
		             return Answer{.headers = {{.name = "X-A", .value = "b\r\nSet-Cookie: c=d"}}};
	             }});
	router->add({.path = "/big",
	             .handler = [](const Call&) { return textAnswer(200, "text/plain", std::string(3'000'000, 'x')); }});
	return router;
}

/// Options for a test: any free port, and no rate that a quick test would meet.
/// @return They.
ServerOptions options() {
	ServerOptions made{.listen = "127.0.0.1:0"};
	made.limits.requestBurst = made.limits.requestsPerSecond = 1e6;
	return made;
}

TEST_CASE("http server: requests on one connection") {
	const Server server(routes(), options());
	HttpClient client(server.port());
	const std::string hello = client.ask("GET", "/hello/World%21");
	CHECK(hello.starts_with("HTTP/1.1 200 OK\r\n"));
	CHECK(hello.ends_with("\r\n\r\nhello World!"));
	CHECK(hello.contains("Connection: keep-alive"));
	CHECK(client.ask("GET", "/hello/a", "If-None-Match: \"v0\", \"v1\"\r\n").starts_with("HTTP/1.1 304 Not Modified"));
	const std::string head = client.ask("HEAD", "/hello/abc");
	CHECK(head.contains("Content-Length: 9\r\n"));
	CHECK(client.ask("POST", "/echo", {}, "the body").ends_with("\r\n\r\nthe body"));
	CHECK(client.ask("POST", "/echo", {}, std::string(1000, 'b')).starts_with("HTTP/1.1 201"));
	CHECK(client.ask("GET", "/hello/%zz").starts_with("HTTP/1.1 400"));
	CHECK(client.ask("GET", "/nowhere").starts_with("HTTP/1.1 404"));
	const std::string wrong = client.ask("DELETE", "/echo");
	CHECK(wrong.starts_with("HTTP/1.1 405"));
	CHECK(wrong.contains("Allow: OPTIONS, POST\r\n"));
	const std::string asked = client.ask("OPTIONS", "/echo");
	CHECK(asked.starts_with("HTTP/1.1 204"));
	CHECK(asked.contains("Allow: OPTIONS, POST\r\n"));
	CHECK(client.ask("GET", "/healthz").starts_with("HTTP/1.1 200"));
	const std::string big = client.ask("GET", "/big");
	CHECK(big.size() > 3'000'000);
	CHECK(server.connections() == 1);
	client.close();
	CHECK(test::until([&server] { return server.connections() == 0; }));
}

TEST_CASE("http server: requests sent ahead are answered in order") {
	const Server server(routes(), options());
	HttpClient client(server.port());
	std::string bytes;
	for(int i = 0; i < 50; ++i) {
		bytes += client.request("POST", "/echo", {}, "body " + std::to_string(i));
		bytes += client.request("GET", "/hello/" + std::to_string(i));
	}
	client.send(bytes);
	for(int i = 0; i < 50; ++i) {
		CHECK(client.answer().ends_with("\r\n\r\nbody " + std::to_string(i)));
		CHECK(client.answer().ends_with("\r\n\r\nhello " + std::to_string(i)));
	}
}

TEST_CASE("http server: what a handler gets wrong stays inside") {
	const Server server(routes(), options());
	HttpClient client(server.port());
	const std::string thrown = client.ask("GET", "/throws");
	CHECK(thrown.starts_with("HTTP/1.1 500"));
	CHECK_FALSE(thrown.contains("secret"));
	const std::string split = client.ask("GET", "/splits");
	CHECK(split.starts_with("HTTP/1.1 500"));
	CHECK_FALSE(split.contains("Set-Cookie"));
}

TEST_CASE("http server: a body that isn't taken") {
	const Server server(routes(), options());
	{ // told before it is sent
		HttpClient client(server.port());
		client.send("POST /echo HTTP/1.1\r\nHost: localhost:" + std::to_string(server.port()) +
		            "\r\nExpect: 100-continue\r\nContent-Length: 2\r\n\r\n");
		CHECK(client.readTo("\r\n\r\n") == "HTTP/1.1 100 Continue\r\n\r\n");
		client.send("ok");
		CHECK(client.answer().ends_with("\r\n\r\nok"));
	}
	{ // never asked for: the answer comes at once, and the connection ends, as what follows can't be told apart
		HttpClient client(server.port());
		client.send("POST /echo HTTP/1.1\r\nHost: localhost:" + std::to_string(server.port()) +
		            "\r\nExpect: 100-continue\r\nContent-Length: 1001\r\n\r\n");
		CHECK(client.answer().starts_with("HTTP/1.1 413"));
		CHECK(client.closed());
	}
	{ // the sender reads its answer even though it is still sending
		HttpClient client(server.port());
		client.send(client.request("POST", "/nowhere", {}, std::string(200'000, 'x')));
		CHECK(client.answer().starts_with("HTTP/1.1 404"));
		CHECK(client.closed());
	}
	{
		HttpClient client(server.port());
		client.send("GET / HTTP/1.1\r\nHost: x\r\nContent-Length: 1\r\nTransfer-Encoding: chunked\r\n\r\nG");
		CHECK(client.answer().starts_with("HTTP/1.1 400"));
		CHECK(client.closed());
	}
}

TEST_CASE("http server: it answers to its own names only") {
	ServerOptions made = options();
	made.entry.url = "https://app.example.com";
	made.origins = {"https://www.example.com"};
	const Server server(routes(), made);
	HttpClient client(server.port());
	CHECK(client.ask("GET", "/hello/a").starts_with("HTTP/1.1 403")); // 127.0.0.1 isn't its name now
	CHECK(client.ask("GET", "/healthz").starts_with("HTTP/1.1 200"));
	const std::string start = "/hello/a HTTP/1.1\r\nHost: app.example.com\r\n";
	client.send("GET " + start + "Origin: https://www.example.com\r\n\r\n");
	CHECK(client.answer().contains("Access-Control-Allow-Origin: https://www.example.com\r\n"));
	client.send("GET " + start + "Origin: https://evil.example\r\n\r\n");
	const std::string other = client.answer();
	CHECK(other.contains("Vary: Origin\r\n"));
	CHECK_FALSE(other.contains("Access-Control-Allow-Origin"));
	client.send("OPTIONS " + start + "Origin: https://www.example.com\r\nAccess-Control-Request-Method: GET\r\n\r\n");
	CHECK(client.answer().contains("Access-Control-Allow-Methods: GET, HEAD, OPTIONS\r\n"));
}

TEST_CASE("http server: rates and connections of an address") {
	ServerOptions made = options();
	made.limits.requestBurst = 3;
	made.limits.requestsPerSecond = 0.001;
	made.limits.connectionsEach = 2;
	const Server server(routes(), made);
	HttpClient client(server.port());
	for(int i = 0; i < 3; ++i) CHECK(client.ask("GET", "/hello/a").starts_with("HTTP/1.1 200"));
	const std::string refused = client.ask("GET", "/hello/a");
	CHECK(refused.starts_with("HTTP/1.1 429"));
	CHECK(refused.contains("Retry-After: "));
	client.close();
	CHECK(test::until([&server] { return server.connections() == 0; }));
	HttpClient first(server.port());
	HttpClient second(server.port());
	CHECK(test::until([&server] { return server.connections() == 2; }));
	HttpClient third(server.port());
	CHECK(third.closed());
}

TEST_CASE("http server: whoever is slow is cut") {
	ServerOptions made = options();
	made.limits.headTime = made.limits.bodyTime = made.limits.idleTime = made.limits.sendTime = 80ms;
	const Server server(routes(), made);
	HttpClient head(server.port());
	head.send("GET /hello/a HT");
	CHECK(head.answer().starts_with("HTTP/1.1 408"));
	CHECK(head.closed());
	HttpClient body(server.port());
	body.send("POST /echo HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(server.port()) +
	          "\r\nContent-Length: 5\r\n\r\nab");
	CHECK(body.answer().starts_with("HTTP/1.1 408"));
	CHECK(body.closed());
	HttpClient idle(server.port());
	CHECK(idle.closed());
	HttpClient reader(server.port()); // asks for more than the system holds for it, and reads none of it
	std::string many;
	for(int i = 0; i < 20; ++i) many += reader.request("GET", "/big");
	reader.send(many);
	CHECK(test::until([&server] { return server.connections() == 0; }));
}

TEST_CASE("http server: readiness, and other routes while it runs") {
	std::atomic<bool> ready{false};
	ServerOptions made = options();
	made.ready = [&ready] { return ready.load(); };
	Server server(routes(), made);
	HttpClient client(server.port());
	CHECK(client.ask("GET", "/readyz").starts_with("HTTP/1.1 503"));
	ready = true;
	CHECK(client.ask("GET", "/readyz").starts_with("HTTP/1.1 200"));
	const auto others = std::make_shared<Router>();
	others->add({.path = "/new", .handler = [](const Call&) { return textAnswer(200, "text/plain", "new"); }});
	server.setRoutes(others);
	CHECK(client.ask("GET", "/hello/a").starts_with("HTTP/1.1 404"));
	CHECK(client.ask("GET", "/new").starts_with("HTTP/1.1 200"));
}

TEST_CASE("http server: too many requests wait") {
	std::promise<void> release;
	const std::shared_future<void> released = release.get_future().share();
	std::atomic<int> running{0};
	const auto router = std::make_shared<Router>();
	router->add({.path = "/slow", .handler = [&running, released](const Call&) {
		             ++running;
		             released.wait();
		             return plainAnswer(200);
	             }});
	ServerOptions made = options();
	made.threads = 1;
	made.limits.requestsWaiting = 1;
	const Server server(router, made);
	HttpClient first(server.port());
	HttpClient second(server.port());
	HttpClient third(server.port());
	first.send(first.request("GET", "/slow"));
	CHECK(test::until([&running] { return running == 1; }));
	second.send(second.request("GET", "/slow"));
	std::this_thread::sleep_for(50ms); // it waits now
	const std::string refused = third.ask("GET", "/slow");
	CHECK(refused.starts_with("HTTP/1.1 503"));
	CHECK(refused.contains("Retry-After: "));
	release.set_value();
	CHECK(first.answer().starts_with("HTTP/1.1 200"));
	CHECK(second.answer().starts_with("HTTP/1.1 200"));
}

TEST_CASE("http server: a polite end") {
	std::promise<void> release;
	const std::shared_future<void> released = release.get_future().share();
	std::atomic<int> running{0};
	const auto router = std::make_shared<Router>();
	router->add({.path = "/slow", .handler = [&running, released](const Call&) {
		             ++running;
		             released.wait();
		             return textAnswer(200, "text/plain", "done");
	             }});
	Server server(router, options());
	HttpClient idle(server.port());
	CHECK(idle.ask("GET", "/healthz").starts_with("HTTP/1.1 200"));
	HttpClient busy(server.port());
	busy.send(busy.request("GET", "/slow"));
	CHECK(test::until([&running] { return running == 1; }));
	CHECK_FALSE(server.drain(50ms)); // the handler runs
	CHECK(idle.closed());
	HttpClient late(server.port());
	CHECK(late.closed());
	release.set_value();
	const std::string last = busy.answer();
	CHECK(last.ends_with("\r\n\r\ndone"));
	CHECK(last.contains("Connection: close\r\n"));
	busy.close();
	CHECK(server.drain(20s));
}

TEST_CASE("http server: where it may listen") {
	const auto listens = [](const std::string& address, bool remote = false) {
		return Server(nullptr, {.listen = address, .allowRemote = remote}).port();
	};
	CHECK_THROWS_AS(listens("0.0.0.0:0"), std::runtime_error);
	CHECK_THROWS_AS(listens("127.0.0.1"), std::runtime_error);
	CHECK_THROWS_AS(listens("127.0.0.1:70000"), std::runtime_error);
	CHECK_THROWS_AS(listens("example.com:0", true), std::runtime_error);
	CHECK(listens("localhost:0") != 0);
}

} // namespace
} // namespace affresco::http
