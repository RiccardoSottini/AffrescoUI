/// @file
/// The example's server over HTTP, asked through the listener's gate without a socket: queries, commands, records,
/// what describes them, and streams (RFC 0009 sections 5 and 6.1).

#include "ApiHarness.hpp"

#include <affresco/contract/Contract.hpp>
#include <affresco/contract/OpenApi.hpp>

using namespace affresco;
using namespace affresco::server;
using namespace affresco::server::test;

TEST_CASE("api: a query is a GET by its name") {
	const ApiRoom api;
	const http::Answer answer = api.get("table-7", "/api/menu?course=main");
	CHECK(answer.status == 200);
	CHECK(answer.type == "application/json");
	const json body = bodyOf(answer);
	REQUIRE(body["value"].size() == 1);
	CHECK(body["value"][0]["name"] == "Carbonara");
	CHECK(bodyOf(api.get("table-7", "/api/menu?course=main&pull=name"))["value"] ==
	      json::array({{{"id", "dish_carbonara"}, {"name", "Carbonara"}}}));
	// What isn't there, and what isn't for whoever asks, are the same
	const http::Answer hidden = api.get("table-7", "/api/tonight?x=1");
	const http::Answer unknown = api.get("table-7", "/api/nothing?x=1");
	CHECK(hidden.status == 404);
	CHECK(*hidden.body == *unknown.body);
	CHECK(api.get("table-7", "/api/menu?curse=main").status == 422);
	CHECK(api.get("table-7", "/api/menu?pull=price,secret").status == 404);
	CHECK(api.send("GET", "/api/menu").status == 401);
	CHECK(api.send("GET", "/api/menu?curse=main").status == 401); // nobody learns what a query is asked with
	CHECK(api.get("over", "/api/menu").status == 401);
	CHECK(bodyOf(api.get("over", "/api/menu"))["title"] == "This sign-in is over.");
}

TEST_CASE("api: an answer the caller has isn't sent again, and another one is") {
	const ApiRoom api;
	const std::string tag = api.get("table-7", "/api/menu").tag;
	CHECK(api.get("table-7", "/api/menu").tag == tag);
	CHECK(api.post("table-7", "/api/placeOrder", carbonara(), "k1").status == 200);
	CHECK(api.get("table-7", "/api/menu").tag != tag);
	CHECK(api.get("table-7", "/api/tableOrder").tag != api.get("table-8", "/api/tableOrder").tag);
}

TEST_CASE("api: a command is a POST by its name, once for each key") {
	const ApiRoom api;
	const http::Answer first = api.post("table-7", "/api/placeOrder", carbonara(), "k1");
	REQUIRE(first.status == 200);
	const json done = bodyOf(first);
	CHECK(done["value"]["total"] == 2800);
	CHECK(done.contains("undo"));
	CHECK(*api.post("table-7", "/api/placeOrder", carbonara(), "k1").body == *first.body);
	CHECK(bodyOf(api.get("table-7", "/api/tableOrder"))["value"]["total"] == 2800);

	const http::Answer refused = api.post("table-7", "/api/placeOrder", carbonara(9), "k2");
	CHECK(refused.status == 409);
	const json problem = bodyOf(refused);
	CHECK(problem["type"] == "/api/rules/neverOversell");
	CHECK(problem["at"] == "lines[0].dish");
	CHECK(problem["instead"]["query"] == "menu");

	const http::Answer keyless =
	    api.send("POST", "/api/placeOrder", {{.name = "authorization", .value = "Bearer table-7"}}, carbonara().dump());
	CHECK(keyless.status == 422);
	CHECK(bodyOf(keyless)["at"] == "Idempotency-Key");
	CHECK(api.post("table-7", "/api/placeOrder", {{"lines", 1}}, "k3").status == 422);
	CHECK(api.post("table-7", "/api/setPrice", json::object(), "k4").status == 404);
	CHECK(api.send("POST", "/api/placeOrder").status == 401);
	CHECK(bodyOf(api.post("table-7", "/api/ask", {{"words", "Hello"}}, "k5"))["title"] ==
	      "This server isn't asked in words.");

	CHECK(api.post("table-7", "/api/undo/" + done["undo"].get<std::string>(), json::object(), "k6").status == 200);
	CHECK(bodyOf(api.get("table-7", "/api/tableOrder"))["value"] == nullptr);
	CHECK(api.post("table-7", "/api/undo/never", json::object(), "k7").status == 404);
}

TEST_CASE("api: too many runs are told to wait, and so is a server that is busy") {
	ApiRoom api;
	int status = 200;
	for(int i = 0; i < 61 && status != 429; ++i)
		status = api.post("table-7", "/api/cancelLine", {{"line", "none"}}, "k" + std::to_string(i)).status;
	CHECK(status == 429);
	api.busy = true;
	CHECK(api.get("table-7", "/api/menu").status == 429);
}

TEST_CASE("api: a record by its id, through the same rules") {
	const ApiRoom api;
	CHECK(bodyOf(api.get("table-7", "/api/nodes/dish_carbonara?pull=name"))["value"] ==
	      json{{"id", "dish_carbonara"}, {"name", "Carbonara"}});
	CHECK(api.get("table-7", "/api/nodes/dish_secret").status == 404);
	CHECK(api.send("GET", "/api/nodes/dish_carbonara").status == 401);
}

TEST_CASE("api: the contract and the OpenAPI document are those of who asks") {
	const ApiRoom api;
	const contract::Contract guest = contract::contractFrom(bodyOf(api.get("table-7", "/api/contract")));
	contract::Contract derived = contract::contractOf(*osteria(), "guest");
	derived.ask = false; // nobody serves it here
	CHECK(guest == derived);
	CHECK(bodyOf(api.get("table-7", "/api/openapi.json")) == contract::openApiOf(derived));
	CHECK(bodyOf(api.get("kitchen", "/api/contract"))["role"] == "kitchen");
	CHECK(api.get("table-7", "/api/contract?role=owner").status == 404);
	CHECK(api.send("GET", "/api/contract").status == 401);
	// Every path of the document is served
	const json document = bodyOf(api.get("table-7", "/api/openapi.json"));
	for(const auto& [path, item] : document["paths"].items())
		for(const auto& [method, operation] : item.items())
			CHECK_MESSAGE(api.router.match(method == "get" ? "GET" : "POST", path).route != nullptr, path);
}

TEST_CASE("api: a watched query is a stream of its answer and its changes") {
	const ApiRoom api;
	const std::vector<http::Header> events = {{.name = "accept", .value = "text/event-stream"}};
	const http::Answer answer = api.get("table-7", "/api/tableOrder?pull=state,total", events);
	// What happens before the stream is open waits for it
	CHECK(api.post("table-7", "/api/placeOrder", carbonara(), "k1").status == 200);
	const Listening order = ApiRoom::listen(answer);
	REQUIRE(order.stream->events.size() == 2);
	CHECK(order.stream->events[0].name == "result");
	CHECK(order.stream->events[0].data == "null");
	CHECK(order.stream->events[1].name == "change");
	CHECK(json::parse(order.stream->events[1].data)[0]["value"]["total"] == 2800);
	const std::string last = order.stream->events[1].id;
	CHECK(last.ends_with("-c1"));

	std::vector<http::Header> again = events;
	again.push_back({.name = "last-event-id", .value = last});
	const Listening back = ApiRoom::listen(api.get("table-7", "/api/tableOrder?pull=state,total", again));
	CHECK(back.stream->events.empty()); // what it has is still so
	CHECK(api.post("table-7", "/api/placeOrder", carbonara(1), "k2").status == 200);
	CHECK(order.stream->events.size() == 3);
	CHECK(back.stream->events.size() == 1);

	order.events.closed(); // it is told nothing more
	CHECK(api.ended == 1);
	CHECK(api.post("table-7", "/api/placeOrder", carbonara(1), "k3").status == 200);
	CHECK(order.stream->events.size() == 3);
	CHECK(back.stream->events.size() == 2);

	CHECK(api.get("table-7", "/api/tonight", events).status == 404);
}

TEST_CASE("api: a stream that never opens leaves no watch behind") {
	const ApiRoom api;
	{
		const http::Answer answer =
		    api.get("table-7", "/api/tableOrder", {{.name = "accept", .value = "text/event-stream"}});
		CHECK(api.ended == 0);
	}
	CHECK(api.ended == 1);
}

TEST_CASE("api: a session that ends takes its streams with it") {
	const ApiRoom api;
	const Listening order =
	    ApiRoom::listen(api.get("table-7", "/api/tableOrder", {{.name = "accept", .value = "text/event-stream"}}));
	REQUIRE(api.ends.size() == 1);
	CHECK(api.ends[0].first == "s7");
	api.ends[0].second();
	CHECK(order.stream->over);
	CHECK(api.post("table-7", "/api/placeOrder", carbonara(), "k1").status == 200);
	CHECK(order.stream->events.size() == 1);
}

TEST_CASE("api: a topic is a stream of its events, for those who may hear it") {
	ApiRoom api;
	const Listening ready = ApiRoom::listen(api.get("table-7", "/api/topics/lineReady"));
	const Listening other = ApiRoom::listen(api.get("table-8", "/api/topics/lineReady"));
	CHECK(ready.stream->events.empty());
	api.room.server.tell("lineReady", {{"table", 7}, {"dish", "Carbonara"}});
	REQUIRE(ready.stream->events.size() == 1);
	CHECK(ready.stream->events[0].name == "lineReady");
	CHECK(json::parse(ready.stream->events[0].data) == json{{"table", 7}, {"dish", "Carbonara"}});
	CHECK(other.stream->events.empty());
	CHECK(api.get("table-7", "/api/topics/orderPlaced").status == 404);
	CHECK(*api.get("table-7", "/api/topics/orderPlaced").body == *api.get("table-7", "/api/topics/never").body);
	CHECK(api.send("GET", "/api/topics/lineReady").status == 401);
}

TEST_CASE("api: a watch that ends says why") {
	ApiRoom api;
	const Listening ready = ApiRoom::listen(api.get("table-7", "/api/topics/lineReady"));
	json other = readServer(std::string(AFFRESCOUI_EXAMPLES) + "/osteria/server/index.server.lisp");
	json& topic = other["program"]["kitchen"]["work.lisp"]["lineReady"];
	std::string text = topic.get<std::string>();
	const std::size_t who = text.find("guest");
	REQUIRE(who != std::string::npos);
	topic = text.replace(who, 5, "owner"); // a guest may not hear it any more
	api.room.server.use(std::make_shared<const Program>(other, "c2"));
	REQUIRE(ready.stream->events.size() == 1);
	CHECK(ready.stream->events[0].name == "refused");
	CHECK(json::parse(ready.stream->events[0].data)["kind"] == "behind");
	CHECK(ready.stream->over);
}
