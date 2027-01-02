/// @file
/// The example's server in GraphQL over HTTP: registered operations, media types and statuses, subscriptions as event
/// streams, and who uses what (RFC 0009 sections 6.2 and 10.2).

#include "ApiHarness.hpp"
#include "http_client.hpp"

#include <affresco/core/Sha256.hpp>
#include <affresco/graphql/Graphql.hpp>

#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace affresco;
using namespace affresco::server;
using namespace affresco::server::test;
using affresco::test::HttpClient;

namespace {

constexpr const char* menu = "query Menu($course: Course) { menu(course: $course) { name price } }"; ///< A question.
constexpr const char* place = "mutation P($lines: [PlaceOrderLine!]!) { placeOrder(input: {lines: $lines}) { order { "
                              "id total } undo } }"; ///< A run.

/// The example's server with its GraphQL binding.
struct GraphRoom {
	/// Opens it. @param open Whether it answers what nobody registered.
	explicit GraphRoom(bool open) {
		graphql::GraphqlOptions options;
		options.api = api.handIn();
		options.ledger = ledger;
		options.open = open;
		options.clock = [this] { return *api.room.clock; };
		addGraphql(api.router, osteria(), std::move(options));
	}
	/// Sends a request. @param who Whose token. @param body It. @param more More headers. @param target Where.
	/// @return The answer.
	http::Answer post(const std::string& who, const json& body, std::vector<http::Header> more = {},
	                  const std::string& target = "/graphql") const {
		more.push_back({.name = "authorization", .value = "Bearer " + who});
		more.push_back({.name = "content-type", .value = "application/json"});
		return api.send("POST", target, std::move(more), body.dump());
	}
	/// Registers an operation. @param text It. @param role For whom. @param who Who does. @return The answer.
	http::Answer add(const std::string& text, const std::string& role, const std::string& who = "owner") const {
		return post(who, {{"query", text}}, {}, "/graphql/operations?role=" + role);
	}

	ApiRoom api;                                                       ///< The server and its routes.
	std::shared_ptr<graphql::Ledger> ledger = graphql::openLedger({}); ///< What was registered, and uses.
};

/// The first error of an answer. @param answer It. @return The error's `extensions`, with its message.
json whyOf(const http::Answer& answer) {
	const json body = bodyOf(answer);
	REQUIRE(body.contains("errors"));
	json why = body["errors"][0]["extensions"];
	why["message"] = body["errors"][0]["message"];
	return why;
}

/// The Accept header of an event stream. @return It.
std::vector<http::Header> events() { return {{.name = "accept", .value = "text/event-stream"}}; }

} // namespace

TEST_CASE("graphql over HTTP: a public server answers what was registered for the caller's role, and nothing else") {
	const GraphRoom room(false);
	const std::string id = "sha256:" + sha256::hex(menu);
	const http::Answer unknown = room.post("table-7", {{"query", menu}});
	CHECK(unknown.status == 404);
	CHECK(whyOf(unknown)["kind"] == "missing");
	CHECK(whyOf(unknown)["at"] == "documentId");
	CHECK(room.post("table-7", {{"documentId", id}}).status == 404);

	const http::Answer added = room.add(menu, "guest");
	REQUIRE(added.status == 200);
	CHECK(bodyOf(added) == json({{"documentId", id}, {"role", "guest"}, {"operations", json::array({"Menu"})}}));
	const json variables = {{"course", "MAIN"}};
	const http::Answer named = room.post("table-7", {{"documentId", id}, {"variables", variables}});
	CHECK(named.status == 200);
	CHECK(bodyOf(named)["data"]["menu"] == json::array({{{"name", "Carbonara"}, {"price", 1400}}}));
	CHECK(*room.post("table-7", {{"query", menu}, {"variables", variables}}).body == *named.body);
	CHECK(room.post("kitchen", {{"documentId", id}}).status == 404); // it was registered for guests
	CHECK(room.post("table-7", {{"query", std::string(menu) + " "}}).status == 404);

	// What the schema is may always be asked, and nothing beside it
	CHECK(room.post("table-7", {{"query", "{ __schema { queryType { name } } }"}}).status == 200);
	CHECK(room.post("table-7", {{"query", "{ __typename menu { name } }"}}).status == 404);
	CHECK(room.post("table-7", {{"query", "query A { __typename } query B { menu { name } }"}}).status == 404);
	CHECK(room.post("table-7", {{"query", "{"}}).status == 404); // not even why it can't be read

	CHECK(room.ledger->remove("guest", id.substr(7)));
	CHECK(room.post("table-7", {{"documentId", id}}).status == 404);
}

TEST_CASE("graphql over HTTP: those who review the server register, what its schema can answer") {
	const GraphRoom room(false);
	CHECK(room.add(menu, "guest", "table-7").status == 403);
	CHECK(room.add(menu, "guest", "kitchen").status == 403);
	CHECK(room.add(menu, "guest", "over").status == 401);
	CHECK(room.add(menu, "nobody").status == 404);
	CHECK(room.add("{ menu { secret } }", "guest").status == 422);
	CHECK(room.add("{ menu {", "guest").status == 400);
	CHECK(room.post("owner", {{"documentId", "sha256:" + sha256::hex(menu)}}, {}, "/graphql/operations").status == 422);
	CHECK(room.ledger->registered().empty());
	CHECK(room.add(menu, "guest").status == 200);
	CHECK(room.add(menu, "guest").status == 200); // again
	REQUIRE(room.ledger->registered().size() == 1);
	CHECK(room.ledger->registered()[0].by == "owner");
	CHECK(room.ledger->registered()[0].at == evening);
}

TEST_CASE("graphql over HTTP: a request is one JSON object with an operation") {
	const GraphRoom room(true);
	const auto status = [&](const std::string& type, const std::string& body) {
		return room.api
		    .send("POST", "/graphql",
		          {{.name = "authorization", .value = "Bearer table-7"}, {.name = "content-type", .value = type}}, body)
		    .status;
	};
	const std::string good = json{{"query", "{ menu { name } }"}}.dump();
	CHECK(status("application/json", good) == 200);
	CHECK(status("Application/JSON; charset=UTF-8", good) == 200);
	CHECK(status("application/json; charset=latin1", good) == 415);
	CHECK(status("text/plain", good) == 415); // what a page of another website may send without asking
	CHECK(status("application/x-www-form-urlencoded", "query=%7Bmenu%7Bname%7D%7D") == 415);
	CHECK(status("application/graphql", "{ menu { name } }") == 415);
	CHECK(status("application/json", "{") == 400);
	CHECK(status("application/json", std::string(5000, '[')) == 400);
	CHECK(status("application/json", "[" + good + "]") == 422); // no batches
	CHECK(status("application/json", "{}") == 422);
	CHECK(status("application/json", R"({"query": 3})") == 422);
	CHECK(status("application/json", R"({"query": "{ menu { name } }", "variables": []})") == 422);
	CHECK(status("application/json", R"({"query": "{ menu { name } }", "variables": null, "extensions": {}})") == 200);
	CHECK(status("application/json", R"({"query": "{ menu { name } }", "operationName": "Other"})") == 422);
	CHECK(status("application/json", R"({"documentId": "sha256:12"})") == 422);
	CHECK(status("application/json",
	             json{{"query", "{ menu { name } }"}, {"documentId", "sha256:" + std::string(64, 'a')}}.dump()) == 422);
	CHECK(status("application/json", R"({"query": "{ menu { name } "})") == 400);
	CHECK(status("application/json", R"({"query": "{ menu { cost } }"})") == 422);
	CHECK(status("application/json", json{{"query", std::string(70'000, ' ') + "{ menu { name } }"}}.dump()) == 400);
	CHECK(room.api.send("POST", "/graphql", {{.name = "content-type", .value = "application/json"}}, good).status ==
	      401);
	CHECK(room.post("table-7", {{"query", "{ menu { name } }"}}, {}, "/graphql?role=owner").status == 404);
}

TEST_CASE("graphql over HTTP: an answer has the type that is asked for, and a status that says what it holds") {
	GraphRoom room(true);
	const auto ask = [&](const std::string& accept, const std::string& text) {
		return room.post("table-7", {{"query", text}}, {{.name = "accept", .value = accept}});
	};
	const std::string fine = "{ menu { name } }";
	const std::string part = "{ menu { name } node(id: \"nothing\") { id } }";
	CHECK(ask("*/*", fine).type == "application/graphql-response+json; charset=utf-8");
	CHECK(ask("application/json;q=0.9, application/graphql-response+json", fine).type ==
	      "application/graphql-response+json; charset=utf-8");
	CHECK(ask("application/json", fine).type == "application/json; charset=utf-8");
	CHECK(ask("text/html", fine).status == 406);
	CHECK(ask("application/graphql-response+json;q=0", fine).status == 406);
	const http::Answer partial = ask("application/json", part);
	CHECK(partial.status == 294);
	CHECK(http::reasonPhrase(294) == "Partial Success");
	CHECK(bodyOf(partial)["data"]["node"].is_null());
	CHECK(bodyOf(partial)["data"]["menu"].size() == 2);
	CHECK(whyOf(partial)["kind"] == "missing");
	CHECK(ask("application/json", "{ nothing }").type == "application/graphql-response+json; charset=utf-8");
	CHECK(ask("application/json", "subscription { tableOrder { total } }").status == 406);
	room.api.busy = true;
	const http::Answer busy = ask("*/*", fine);
	CHECK(busy.status == 429);
	CHECK(whyOf(busy)["kind"] == "limit");
	const http::Answer nobody = room.api.send("GET", "/graphql?query=%7Bmenu%7Bname%7D%7D");
	CHECK(nobody.status == 401);
	REQUIRE(nobody.headers.size() == 1);
	CHECK(nobody.headers[0].name == "WWW-Authenticate");
}

TEST_CASE("graphql over HTTP: GET reads, and never runs") {
	const GraphRoom room(false);
	REQUIRE(room.add(menu, "guest").status == 200);
	REQUIRE(room.add(place, "guest").status == 200);
	const std::string id = "/graphql?documentId=sha256%3A" + sha256::hex(menu);
	const http::Answer answer = room.api.get("table-7", id + "&variables=%7B%22course%22%3A%22DESSERT%22%7D");
	CHECK(answer.status == 200);
	CHECK(bodyOf(answer)["data"]["menu"][0]["name"] == "Tiramisu");
	CHECK(room.api.get("table-7", id + "&variables=%7B").status == 400);
	CHECK(room.api.get("table-7", id + "&variables=3").status == 422);
	CHECK(room.api.get("table-7", id + "&documentId=x").status == 422);
	CHECK(room.api.get("table-7", "/graphql").status == 422);
	const http::Answer run = room.api.get("table-7", "/graphql?documentId=sha256:" + sha256::hex(place));
	CHECK(run.status == 405);
	REQUIRE(run.headers.size() == 1);
	CHECK(run.headers[0].value == "POST");
	CHECK(bodyOf(room.api.get("table-7", "/api/tableOrder"))["value"].is_null());
}

TEST_CASE("graphql over HTTP: a run is done once for each key, and a refusal is among the errors") {
	const GraphRoom room(false);
	REQUIRE(room.add(place, "guest").status == 200);
	const auto order = [&](int count, const std::string& key) {
		return room.post("table-7",
		                 {{"query", place},
		                  {"variables", {{"lines", json::array({{{"dish", "dish_carbonara"}, {"count", count}}})}}}},
		                 {{.name = "idempotency-key", .value = key}});
	};
	const http::Answer first = order(2, "k1");
	REQUIRE(first.status == 200);
	CHECK(bodyOf(first)["data"]["placeOrder"]["order"]["total"] == 2800);
	CHECK(bodyOf(order(2, "k1"))["data"] == bodyOf(first)["data"]);
	CHECK(bodyOf(room.api.get("table-7", "/api/tableOrder"))["value"]["total"] == 2800);
	const http::Answer refused = order(9, "k2");
	CHECK(refused.status == 294);
	CHECK(bodyOf(refused)["data"]["placeOrder"].is_null());
	CHECK(whyOf(refused)["rule"] == "neverOversell");
	CHECK(whyOf(refused)["at"] == "input.lines[0].dish");
	CHECK(bodyOf(refused)["errors"][0]["path"] == json::array({"placeOrder"}));
}

TEST_CASE("graphql over HTTP: a subscription is an event stream, told whole each time") {
	const GraphRoom room(false);
	const std::string text = "subscription { order: tableOrder { total lines { count } } }";
	REQUIRE(room.add(text, "guest").status == 200);
	Listening const table = ApiRoom::listen(room.post("table-7", {{"query", text}}, events()));
	REQUIRE(table.stream->events.size() == 1);
	CHECK(table.stream->events[0].name == "next");
	CHECK(json::parse(table.stream->events[0].data)["data"]["order"].is_null());
	REQUIRE(room.api.post("table-7", "/api/placeOrder", carbonara(), "k1").status == 200);
	REQUIRE(room.api.post("table-8", "/api/placeOrder", carbonara(1), "k1").status == 200);
	REQUIRE(table.stream->events.size() == 2); // the other table's is not its business
	const json told = json::parse(table.stream->events[1].data);
	CHECK(told["data"] == json({{"order", {{"total", 2800}, {"lines", json::array({{{"count", 2}}})}}}}));
	table.events.closed();
	CHECK(room.api.ended == 1);
	REQUIRE(room.api.post("table-7", "/api/placeOrder", carbonara(1), "k2").status == 200);
	CHECK(table.stream->events.size() == 2); // the watch went with the stream

	// The session's end ends it
	Listening const again =
	    ApiRoom::listen(room.api.get("table-7", "/graphql?documentId=sha256:" + sha256::hex(text), events()));
	CHECK(json::parse(again.stream->events.at(0).data)["data"]["order"]["total"] == 4200);
	room.api.ends.back().second();
	CHECK(again.stream->over);

	// What is refused isn't a stream
	GraphRoom open(true);
	open.api.busy = true;
	CHECK(open.post("table-7", {{"query", text}}, events()).status == 429);
}

TEST_CASE("graphql over HTTP: a topic is heard, an answer may be streamed, and a program that changes ends a watch") {
	GraphRoom room(true);
	Listening const kitchen =
	    ApiRoom::listen(room.post("kitchen", {{"query", "subscription { orderPlaced { table } }"}}, events()));
	CHECK(kitchen.stream->events.empty());
	room.api.room.server.tell("orderPlaced", {{"order", "o1"}, {"table", 7}});
	REQUIRE(kitchen.stream->events.size() == 1);
	CHECK(json::parse(kitchen.stream->events[0].data)["data"] == json({{"orderPlaced", {{"table", 7}}}}));

	const Listening once = ApiRoom::listen(room.post("table-7", {{"query", "{ menu { name } }"}}, events()));
	REQUIRE(once.stream->events.size() == 2);
	CHECK(json::parse(once.stream->events[0].data)["data"]["menu"].size() == 2);
	CHECK(once.stream->events[1].name == "complete");
	CHECK(once.stream->over);

	const Listening board =
	    ApiRoom::listen(room.post("kitchen", {{"query", "subscription { kitchenBoard { count } }"}}, events()));
	json files = readServer(std::string(AFFRESCOUI_EXAMPLES) + "/osteria/server/index.server.lisp");
	json& controller = files["program"]["kitchen"]["controller.lisp"];
	std::string renamed = controller["kitchenBoard"];
	renamed.replace(renamed.find("kitchenBoard"), 12, "waitingLines");
	controller.erase("kitchenBoard");
	controller["waitingLines"] = renamed;
	room.api.room.server.use(std::make_shared<const Program>(files, "c2"));
	REQUIRE(board.stream->events.size() == 3);
	CHECK(json::parse(board.stream->events[1].data)["errors"][0]["extensions"]["kind"] == "behind");
	CHECK(board.stream->events[2].name == "complete");
	CHECK(board.stream->over);
}

TEST_CASE("graphql over HTTP: who uses a part of the server is counted by caller, for thirty days") {
	const auto ledger = graphql::openLedger({});
	const std::int64_t today = evening / 86'400'000;
	{
		GraphRoom room(true);
		graphql::GraphqlOptions options;
		options.api = room.api.handIn();
		options.ledger = std::shared_ptr<graphql::Ledger>(ledger.get(), [](graphql::Ledger*) {});
		options.open = true;
		options.path = "/counted";
		options.clock = [&room] { return *room.api.room.clock; };
		addGraphql(room.api.router, osteria(), std::move(options));
		const json asked = {{"query", menu}};
		for(int i = 0; i < 3; ++i) CHECK(room.post("table-7", asked, {}, "/counted").status == 200);
		CHECK(room.post("table-8", {{"query", "{ menu { name } }"}}, {}, "/counted").status == 200);
		CHECK(room.post("table-8", {{"query", "{ menu { cost } }"}}, {}, "/counted").status == 422); // used nothing
	} // what was counted is written as the routes go
	const auto price = ledger->usesOf("/models/dishes/fields/price", today - graphql::daysOfUses);
	REQUIRE(price.size() == 1);
	CHECK(price[0].caller == "table-7");
	CHECK(price[0].role == "guest");
	CHECK(price[0].count == 3);
	CHECK(price[0].day == today);
	CHECK(ledger->usesOf("/queries/menu", today).size() == 2);
	CHECK(ledger->usesOf("/models/dishes/fields/pri", today).empty());
	CHECK(ledger->usesOf("/queries/menu", today + 1).empty());
	ledger->forget(today + 1);
	CHECK(ledger->usesOf("/queries/menu", 0).empty());
}

TEST_CASE("graphql: a ledger's callers and operations are bounded") {
	const auto ledger = graphql::openLedger({});
	std::vector<graphql::Use> uses;
	uses.reserve(graphql::maxCallersOfAPart + 50);
	for(std::size_t i = 0; i < graphql::maxCallersOfAPart + 50; ++i)
		uses.push_back(
		    {.part = "/queries/menu", .role = "guest", .caller = "c" + std::to_string(i), .day = 1, .count = 2});
	ledger->add(uses);
	const auto all = ledger->usesOf("/queries/menu", 0);
	REQUIRE(all.size() == 1'000);
	CHECK(all[0].caller.empty());
	CHECK(all[0].count == 100);
	for(std::size_t i = 0; i < graphql::maxRegistered; ++i)
		REQUIRE(ledger->keep({.hash = std::to_string(i), .role = "guest", .text = "{x}", .by = "owner", .at = 1}));
	CHECK_FALSE(ledger->keep({.hash = "more", .role = "guest", .text = "{x}", .by = "owner", .at = 1}));
	CHECK(ledger->keep({.hash = "7", .role = "guest", .text = "{x}", .by = "owner", .at = 1}));
}

TEST_CASE("graphql over HTTP: the schema of who asks, as text") {
	const GraphRoom room(false);
	const http::Answer guest = room.api.get("table-7", "/graphql/schema");
	CHECK(guest.status == 200);
	CHECK(guest.body->contains("type Query"));
	CHECK_FALSE(guest.body->contains("tonight"));
	CHECK(room.api.get("owner", "/graphql/schema").body->contains("tonight"));
	CHECK(room.api.get("table-7", "/graphql/schema?role=owner").status == 404);
	CHECK(room.api.send("GET", "/graphql/schema").status == 401);
}

TEST_CASE("graphql over HTTP: over a real connection, the wire's own example is registered, asked and watched") {
	GraphRoom room(false);
	const http::ServerOptions how{.listen = "127.0.0.1:0", .sessionCookie = "sid"};
	const http::Server listener{std::make_shared<const http::Router>(std::move(room.api.router)), how};
	const std::ifstream file(std::string(AFFRESCOUI_RFCS) +
	                         "/prototypes/0009-client-server/osteria/wire/order.graphql");
	const std::string wire = (std::ostringstream() << file.rdbuf()).str();
	const std::string type = "Content-Type: application/json\r\n";
	HttpClient client(listener.port());
	const std::string added = client.ask("POST", "/graphql/operations?role=guest",
	                                     "Authorization: Bearer owner\r\n" + type, json{{"query", wire}}.dump());
	REQUIRE(added.starts_with("HTTP/1.1 200 OK"));
	const std::string id = json::parse(added.substr(added.find("\r\n\r\n")))["documentId"];
	const std::string asTable = "Authorization: Bearer table-7\r\n";
	HttpClient watching(listener.port());
	watching.send(watching.request("GET", "/graphql?operationName=TableOrder&documentId=" + id,
	                               asTable + "Accept: text/event-stream\r\n"));
	CHECK(watching.readTo("\r\n\r\n").contains("Content-Type: text/event-stream"));
	CHECK(watching.readTo("\n\n").starts_with("event: next\ndata: {\"data\":{\"tableOrder\":null}"));
	const auto ask = [&](const std::string& operation) {
		return client.ask("POST", "/graphql", asTable + type,
		                  json{{"documentId", id}, {"operationName", operation}}.dump());
	};
	const std::string read = ask("Menu");
	CHECK(read.starts_with("HTTP/1.1 200 OK"));
	CHECK(read.contains("Content-Type: application/graphql-response+json"));
	CHECK(read.contains("Carbonara"));
	CHECK(ask("PlaceOrder").contains("\"total\":2800"));
	CHECK(watching.readTo("\n\n").contains("2800"));
	CHECK(client.ask("GET", "/graphql?documentId=" + id + "&operationName=PlaceOrder", asTable)
	          .starts_with("HTTP/1.1 405"));
}
