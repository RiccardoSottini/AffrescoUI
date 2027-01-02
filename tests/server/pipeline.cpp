/// @file
/// Every call's way through the server, on Osteria: reads through the rules, commands, refusals of every kind, keys,
/// undo, watches and limits (RFC 0009 section 5).

#include "Osteria.hpp"

#include <affresco/data/Delivery.hpp>

#include <algorithm>

using namespace affresco;
using namespace affresco::server;
using namespace affresco::server::test;

TEST_CASE("a read gives what the rules let through, and its version") {
	Room room;
	const Result menu = done(room.read(Room::guest(7), "menu"));
	CHECK(menu.value == json::parse(R"([{"id":"dish_tiramisu","name":"Tiramisu","course":"dessert","price":700},
		{"id":"dish_carbonara","name":"Carbonara","course":"main","price":1400}])"));
	CHECK(menu.version == 0);
	CHECK(done(room.read(Room::guest(7), "menu", {{"course", "main"}})).value.size() == 1);  // an argument given
	CHECK(done(room.read(Room::guest(7), "menu", {{"course", nullptr}})).value.size() == 2); // and one left empty
	CHECK(done(room.read(Room::staff("owner"), "menu")).value[1]["left"] == 5); // the owner is given every field
	CHECK(done(room.read(Room::guest(7), "menu", json::object(), {"name"})).value[0] ==
	      json{{"id", "dish_tiramisu"}, {"name", "Tiramisu"}});
}

TEST_CASE("an order is placed whole, and what it reads and says is the table's") {
	Room room;
	const Result order = done(room.run(Room::guest(7), "placeOrder", carbonara(), "k1"));
	CHECK(order.version == 1);
	CHECK(order.value["total"] == 2800);
	CHECK(order.value["state"] == "open");
	CHECK(order.value["id"].get<std::string>().starts_with("order_"));
	CHECK(the(room.store.get("dishes", "dish_carbonara")).fields["left"] == 3);
	const json table = done(room.read(Room::guest(7), "tableOrder")).value;
	CHECK(table["lines"][0]["dish"] == json{{"id", "dish_carbonara"}, {"name", "Carbonara"}, {"price", 1400}});
	CHECK(table["lines"][0]["count"] == 2);
	CHECK(done(room.read(Room::guest(8), "tableOrder")).value.is_null());
	CHECK(done(room.read(Room::staff("kitchen"), "kitchenBoard")).value[0]["order"]["table"] == 7);

	const std::vector<data::Message> messages = data::waiting(room.store, evening, 10);
	REQUIRE(messages.size() == 2);
	CHECK(messages[0].kind == "queue");
	CHECK(messages[0].name == "tickets");
	CHECK(messages[1].body == json{{"order", order.value["id"]}, {"table", 7}});
	CHECK(room.heard->wakes == 1);
	const data::RunNote note = data::runs(room.store, 1).front();
	CHECK(note.command == "placeOrder");
	CHECK(note.viewer == "table-7");
	CHECK(note.commit == "c1");
	CHECK(done(room.run(Room::guest(7), "placeOrder", carbonara(1), "k2")).value["total"] == 4200); // the same order
	CHECK(room.store.size("orders") == 1);
}

TEST_CASE("the same key gets the first answer again") {
	Room room;
	const Result first = done(room.run(Room::guest(7), "placeOrder", carbonara(), "k1"));
	const Result again = done(room.run(Room::guest(7), "placeOrder", carbonara(), "k1"));
	CHECK(again.again);
	CHECK(again.value == first.value);
	CHECK(again.version == first.version);
	CHECK(again.undo == first.undo);
	CHECK(room.store.size("lines") == 1);
	CHECK_FALSE(done(room.run(Room::guest(8), "placeOrder", carbonara(1), "k1")).again); // another viewer's key
	CHECK(refused(room.run(Room::guest(7), "cancelLine", {{"line", "x"}}, "k1")).at == "key");
}

TEST_CASE("refusals: shape names the place") {
	Room room;
	const Refusal missing = refused(room.run(Room::guest(7), "placeOrder"));
	CHECK(missing.kind == RefusalKind::Shape);
	CHECK(missing.at == "with.lines");
	const Refusal wrong =
	    refused(room.run(Room::guest(7), "placeOrder", {{"lines", {{{"dish", "dish_carbonara"}, {"count", 1.5}}}}}));
	CHECK(wrong.kind == RefusalKind::Shape);
	CHECK(wrong.at == "with.lines[0].count");
	CHECK(refused(room.read(Room::guest(7), "menu", {{"colour", "red"}})).at == "with.colour");
	CHECK(refused(room.read(Room::guest(7), "menu", {{"course", "soup"}})).kind == RefusalKind::Shape);
}

TEST_CASE("refusals: nobody signed in") {
	Room room;
	CHECK(refused(room.read({}, "menu")).kind == RefusalKind::SignIn);
	CHECK(refused(room.run({}, "placeOrder", carbonara())).kind == RefusalKind::SignIn);
}

TEST_CASE("refusals: what must hold, with its sentence, its place and what to do instead") {
	Room room;
	const Refusal oversold = refused(room.run(Room::guest(7), "placeOrder", carbonara(6)));
	CHECK(oversold.toJson() == json::parse(R"({"kind":"rule","rule":"neverOversell",
		"message":"A dish is never ordered when none is left.","at":"with.lines[0].dish",
		"instead":{"query":"menu","note":"The menu, to choose something else."}})"));
	CHECK(oversold.mustHold);
	CHECK(room.store.size("orders") == 0); // nothing of it was written
	CHECK(the(room.store.get("dishes", "dish_carbonara")).fields["left"] == 5);
	CHECK(data::waiting(room.store, evening, 10).empty());
}

TEST_CASE("refusals: a middleware, before the command") {
	Room room;
	*room.clock = evening + 7 * std::int64_t{3600000} + 1800000; // four in the morning in Rome
	const Refusal closed = refused(room.run(Room::guest(7), "placeOrder", carbonara()));
	CHECK(closed.kind == RefusalKind::Rule);
	CHECK(closed.rule == "kitchenHours");
	CHECK(closed.message == "The kitchen takes orders from six in the evening until eleven at night.");
	CHECK(closed.instead["query"] == "menu");
	CHECK_FALSE(closed.mustHold);
	(void)done(room.read(Room::guest(7), "menu")); // it stands before nothing else
}

TEST_CASE("refusals: what isn't there and what isn't for this viewer look the same") {
	Room room;
	room.give("orders", {{"id", "order_8c2"}, {"table", 8}, {"placedAt", evening}});
	Request node;
	node.node = "order_8c2";
	const json hidden = refused(room.server.call(Room::guest(7), node)).toJson();
	CHECK(hidden["kind"] == "missing");
	CHECK(done(room.server.call(Room::guest(8), node)).value["table"] == 8);
	node.node = "order_none";
	CHECK(refused(room.server.call(Room::guest(7), node)).toJson() == hidden);

	const json noSuch = refused(room.run(Room::guest(7), "noSuchCommand")).toJson();
	CHECK(refused(room.run(Room::guest(7), "setPrice", {{"dish", "dish_carbonara"}, {"price", 1}})).toJson() == noSuch);
	CHECK(refused(room.read(Room::guest(7), "todaysOrders")).toJson() ==
	      refused(room.read(Room::guest(7), "nothing")).toJson());
	const Refusal left = refused(room.read(Room::guest(7), "menu", json::object(), {"name", "left"}));
	CHECK(left.toJson() == refused(room.read(Room::guest(7), "menu", json::object(), {"name", "nothing"})).toJson());
	CHECK(left.at == "pull[1]");
	const Refusal secret =
	    refused(room.run(Room::guest(7), "placeOrder", {{"lines", {{{"dish", "dish_secret"}, {"count", 1}}}}}));
	CHECK(secret.kind == RefusalKind::Missing);
	CHECK(secret.at == "with.lines[0].dish");
}

TEST_CASE("refusals: too often and too large") {
	Room room;
	for(int i = 0; i < 60; ++i) (void)room.run(Room::guest(7), "cancelLine", {{"line", "none"}});
	CHECK(refused(room.run(Room::guest(7), "placeOrder", carbonara())).kind == RefusalKind::Limit);
	(void)done(room.run(Room::guest(8), "placeOrder", carbonara())); // each viewer has its own
	*room.clock += 60001;
	(void)done(room.run(Room::guest(7), "placeOrder", carbonara(1)));
	CHECK(refused(room.read(Room::guest(7), "menu", {{"course", std::string(70000, 'a')}})).kind == RefusalKind::Limit);
	json deep = nullptr;
	for(int i = 0; i < 40; ++i) deep = json::array({deep});
	CHECK(refused(room.read(Room::guest(7), "menu", {{"course", deep}})).kind == RefusalKind::Limit);
}

TEST_CASE("rules hold for the owner too") {
	Room room;
	const std::string order = done(room.run(Room::guest(7), "placeOrder", carbonara())).value["id"];
	const std::string line = room.store.query({.from = "lines", .where = {}, .sort = {}}).front().id;
	(void)done(room.run(Room::staff("owner"), "markPaid", {{"order", order}, {"amount", 2800}}));
	CHECK(room.heard->lines == json::parse(R"([{"level":"info","message":"A payment arrived.","fields":{"order":")" +
	                                       order + R"(","amount":2800}}])"));
	const Refusal paid = refused(room.run(Room::staff("owner"), "cancelLine", {{"line", line}}));
	CHECK(paid.rule == "paidIsFinal");
	CHECK(room.store.size("lines") == 1);
}

TEST_CASE("a line the kitchen has started stays") {
	Room room;
	(void)done(room.run(Room::guest(7), "placeOrder", carbonara()));
	const std::string line = room.store.query({.from = "lines", .where = {}, .sort = {}}).front().id;
	CHECK(refused(room.run(Room::guest(8), "cancelLine", {{"line", line}})).kind == RefusalKind::Missing);
	CHECK(done(room.run(Room::staff("kitchen"), "moveLine", {{"line", line}})).value["state"] == "cooking");
	CHECK(refused(room.run(Room::guest(7), "cancelLine", {{"line", line}})).rule == "cookedIsCooked");
	for(const char* state : {"ready", "served", "served"})
		CHECK(done(room.run(Room::staff("kitchen"), "moveLine", {{"line", line}})).value["state"] == state);
}

TEST_CASE("a run is taken back while its condition holds") {
	Room room;
	const Result order = done(room.run(Room::guest(7), "placeOrder", carbonara()));
	REQUIRE_FALSE(order.undo.empty());
	CHECK(refused(room.server.undo(Room::guest(8), order.undo, "")).kind == RefusalKind::Missing);
	CHECK(done(room.server.undo(Room::guest(7), order.undo, "")).version == 2);
	CHECK(room.store.size("orders") == 0);
	CHECK(room.store.size("lines") == 0);
	CHECK(the(room.store.get("dishes", "dish_carbonara")).fields["left"] == 5);

	const Result second = done(room.run(Room::guest(7), "placeOrder", carbonara()));
	const std::string line = room.store.query({.from = "lines", .where = {}, .sort = {}}).front().id;
	(void)done(room.run(Room::staff("kitchen"), "moveLine", {{"line", line}}));
	const Refusal late = refused(room.server.undo(Room::guest(7), second.undo, ""));
	CHECK(late.kind == RefusalKind::Rule);
	CHECK(late.rule == "placeOrder");
	CHECK(room.store.size("orders") == 1);
}

TEST_CASE("the day is added up and closed") {
	Room room;
	const std::string order = done(room.run(Room::guest(7), "placeOrder", carbonara())).value["id"];
	(void)done(room.run(Room::staff("owner"), "markPaid", {{"order", order}, {"amount", 2800}}));
	CHECK(done(room.read(Room::staff("owner"), "tonight")).value ==
	      json::parse(R"({"takings":2800,"orders":1,"byDish":{"dish_carbonara":1}})"));
	const json day = done(room.run(Room::staff("owner"), "endDay")).value;
	CHECK(day["takings"] == 2800);
	CHECK(day["date"] == "2027-01-15");
	CHECK_FALSE(the(room.store.get("dishes", "dish_carbonara")).fields.contains("left"));
	CHECK(refused(room.run(Room::staff("owner"), "endDay")).rule == "unique");
}

TEST_CASE("a watch is told of what changed its answer, and of nothing else") {
	Room room;
	std::vector<Change> board;
	std::vector<Change> table;
	std::uint64_t boardWatch = 0;
	std::uint64_t tableWatch = 0;
	Request request;
	request.verb = Verb::Watch;
	request.name = "kitchenBoard";
	json shown =
	    done(room.server.watch(
	             Room::staff("kitchen"), request, "tablet", [&](const Change& c) { board.push_back(c); }, boardWatch))
	        .value;
	CHECK(shown == json::array());
	request.name = "tableOrder";
	(void)done(
	    room.server.watch(Room::guest(8), request, "phone", [&](const Change& c) { table.push_back(c); }, tableWatch));

	(void)done(room.run(Room::guest(7), "placeOrder", carbonara()));
	REQUIRE(board.size() == 1);
	CHECK(board[0].version == 1);
	shown = shown.patch(board[0].patch);
	CHECK(shown == done(room.read(Room::staff("kitchen"), "kitchenBoard")).value);
	CHECK(table.empty()); // another table's

	const auto asked = std::ranges::count(room.heard->spans, "watch tableOrder", &Span::name);
	(void)done(room.run(Room::staff("owner"), "setPrice", {{"dish", "dish_tiramisu"}, {"price", 800}}));
	CHECK(std::ranges::count(room.heard->spans, "watch tableOrder", &Span::name) ==
	      asked); // it wasn't even asked again
	CHECK(board.size() == 1);

	(void)done(room.run(Room::guest(8), "placeOrder", carbonara(1)));
	REQUIRE(table.size() == 1);
	CHECK(json().patch(table[0].patch)["total"] == 1400);
	room.server.unwatch(tableWatch);
	room.server.leave("tablet");
	(void)done(room.run(Room::guest(8), "placeOrder", carbonara(1)));
	CHECK(table.size() == 1);
	CHECK(board.size() == 2);
}

TEST_CASE("a watch goes on from a version, and a connection holds so many") {
	Room room;
	(void)done(room.run(Room::guest(7), "placeOrder", carbonara()));
	Request request;
	request.verb = Verb::Watch;
	request.name = "menu";
	request.since = 1;
	std::uint64_t id = 0;
	CHECK(done(room.server.watch(Room::guest(7), request, "phone", [](const Change&) {}, id)).again);
	request.since = 0;
	CHECK(done(room.server.watch(Room::guest(7), request, "phone", [](const Change&) {}, id)).value.size() == 2);
	for(int i = 2; i < 32; ++i)
		(void)done(room.server.watch(Room::guest(7), request, "phone", [](const Change&) {}, id));
	CHECK(refused(room.server.watch(
	                  Room::guest(7), request, "phone", [](const Change&) {}, id))
	          .kind == RefusalKind::Limit);
	(void)done(room.server.watch(Room::guest(7), request, "laptop", [](const Change&) {}, id));
}

TEST_CASE("a topic tells those who may hear it") {
	Room room;
	int seven = 0;
	int eight = 0;
	int kitchen = 0;
	Request request;
	request.verb = Verb::Watch;
	request.name = "lineReady";
	std::uint64_t id = 0;
	(void)done(
	    room.server.watch(Room::guest(7), request, "a", [&](const Change& c) { seven += c.value["table"] == 7; }, id));
	(void)done(room.server.watch(Room::guest(8), request, "b", [&](const Change&) { ++eight; }, id));
	(void)done(room.server.watch(Room::staff("kitchen"), request, "c", [&](const Change&) { ++kitchen; }, id));
	room.server.tell("lineReady", {{"table", 7}, {"dish", "Carbonara"}});
	CHECK(seven == 1);
	CHECK(eight == 0);
	CHECK(kitchen == 1);
	request.name = "orderPlaced";
	CHECK(refused(room.server.watch(
	                  Room::guest(7), request, "a", [](const Change&) {}, id))
	          .kind == RefusalKind::Missing);
}

TEST_CASE("roles come from how someone signed in, or from a record") {
	Room room;
	room.give("staff", {{"person", "ana"}, {"name", "Ana"}, {"role", "owner"}});
	CHECK(room.server.rolesOf({.id = "table-7", .roles = {}, .way = "code"}) == std::vector<std::string>{"guest"});
	CHECK(room.server.rolesOf({.id = "ana", .roles = {}, .way = "token"}) == std::vector<std::string>{"owner"});
	CHECK(room.server.rolesOf({.id = "someone", .roles = {}, .way = "token"}).empty());
	CHECK(room.server.rolesOf({.id = "ana", .roles = {}, .way = "guessed"}).empty());
}
