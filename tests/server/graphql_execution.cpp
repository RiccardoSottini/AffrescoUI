/// @file
/// Operations answered by the example's server: what is asked, what is refused, and how often the store is.

#include "Graph.hpp"

#include <doctest/doctest.h>

#include <fstream>
#include <map>
#include <sstream>
#include <string>

namespace affresco::graphql {

using server::test::carbonara;
using server::test::done;
using test::answerOf;
using test::ready;
using test::Room;
using test::schemaFor;

namespace {

/// Records that count how often they are asked.
class Counting final : public server::Records {
public:
	/// Counts for others. @param inner They. @param count Gets the count.
	Counting(std::unique_ptr<server::Records> inner, std::shared_ptr<int> count)
	    : inner_(std::move(inner)), count_(std::move(count)) {}
	void follow(const json& models) override { inner_->follow(models); }
	std::vector<json> get(const std::string& model, const std::vector<std::string>& ids) override {
		++*count_;
		return inner_->get(model, ids);
	}
	std::vector<json> query(const json& query) override {
		++*count_;
		return inner_->query(query);
	}
	std::uint64_t version() override { return inner_->version(); }
	void begin() override { inner_->begin(); }
	json insert(const std::string& model, const json& fields, const std::string& author) override {
		return inner_->insert(model, fields, author);
	}
	json update(const std::string& model, const std::string& id, const json& fields,
	            const std::string& author) override {
		return inner_->update(model, id, fields, author);
	}
	void remove(const std::string& model, const std::string& id, const std::string& author) override {
		inner_->remove(model, id, author);
	}
	std::uint64_t commit(const data::RunNote& run, const std::vector<data::Message>& messages) override {
		return inner_->commit(run, messages);
	}
	void rollback() override { inner_->rollback(); }
	std::optional<data::RunNote> ran(const std::string& viewer, const std::string& key) override {
		return inner_->ran(viewer, key);
	}
	std::optional<data::RunNote> runOf(const std::string& token) override { return inner_->runOf(token); }
	std::vector<std::pair<std::string, std::string>> takeBack(const data::RunNote& run,
	                                                          const std::string& author) override {
		return inner_->takeBack(run, author);
	}

private:
	std::unique_ptr<server::Records> inner_; ///< They.
	std::shared_ptr<int> count_;             ///< The count.
};

/// The operations of the RFC's prototype (wire/order.graphql). @return Its text.
std::string prototypeOperations() {
	const std::ifstream file(std::string(AFFRESCOUI_RFCS) +
	                         "/prototypes/0009-client-server/osteria/wire/order.graphql");
	std::ostringstream text;
	text << file.rdbuf();
	return text.str();
}

/// Why an operation can't be tried. @param text It. @param asked What comes with it. @return The error.
Error untried(const std::string& text, const Asked& asked) {
	try {
		const Execution execution(ready(text), asked);
	} catch(const Untried& error) {
		return error.error();
	}
	FAIL(text);
	return {};
}

} // namespace

TEST_CASE("graphql execution: the operations of the RFC's prototype") {
	Room room;
	const auto prepared = ready(prototypeOperations());
	const auto guest = Room::guest(7);
	Execution menu(prepared, {.operation = "Menu"});
	menu.ask(room.server, guest);
	CHECK(menu.answer().toJson().dump() ==
	      R"({"data":{"menu":[{"id":"dish_carbonara","name":"Carbonara","price":1400}]},"extensions":{"version":0}})");

	Execution placing(prepared, {.operation = "PlaceOrder", .key = "k1"});
	placing.ask(room.server, guest);
	const json placed = placing.answer().toJson();
	const json& order = placed["data"]["placeOrder"]["order"];
	CHECK(order["state"] == "OPEN");
	CHECK(order["total"] == 2800);
	CHECK(placed["data"]["placeOrder"]["undo"].is_string());
	Execution again(prepared, {.operation = "PlaceOrder", .key = "k1"}); // the same key: nothing runs
	again.ask(room.server, guest);
	CHECK(again.answer().toJson()["data"] == placed["data"]);
	CHECK(server::openRecords(room.store)->get("dishes", {"dish_carbonara"}).at(0)["left"] == 3);

	Execution table(prepared, {.operation = "TableOrder"});
	CHECK(table.kind() == Operation::Kind::Subscription);
	std::uint64_t id = 0;
	std::vector<server::Change> changes;
	const server::Answer first = room.server.watch(
	    guest, table.watched(), "c", [&](const server::Change& change) { changes.push_back(change); }, id);
	json value = done(first).value;
	CHECK(
	    table.told(value, 1).toJson()["data"].dump() ==
	    R"({"tableOrder":{"state":"OPEN","total":2800,"lines":[{"count":2,"state":"WAITING","dish":{"name":"Carbonara","price":1400}}]}})");
	(void)done(room.run(guest, "placeOrder", carbonara(1), "k2"));
	REQUIRE(changes.size() == 1);
	value = value.patch(changes[0].patch);
	CHECK(table.told(value, changes[0].version).toJson()["data"]["tableOrder"]["total"] == 4200);
}

TEST_CASE("graphql execution: names, fragments, directives and variables") {
	Room room;
	(void)done(room.run(Room::guest(7), "placeOrder", carbonara(2), "k"));
	const json answer = answerOf(room, Room::guest(7), R"(
		query Q($course: Course = DESSERT, $all: Boolean!, $no: Boolean! = true) {
			sweet: menu(course: $course) { ...D price @include(if: $all) course @skip(if: $no) }
			all: menu { name ... @include(if: $all) { photo } }
			tableOrder { __typename lines { n: count ...L ...L2 } }
			__typename
		}
		fragment D on Dish { kind: __typename label: name }
		fragment L on Line { dish { name } }
		fragment L2 on Line { dish { id } count })",
	                             {.variables = {{"all", false}, {"unknown", 1}}});
	CHECK(
	    answer["data"].dump() ==
	    R"({"sweet":[{"kind":"Dish","label":"Tiramisu"}],"all":[{"name":"Tiramisu"},{"name":"Carbonara"}],)"
	    R"("tableOrder":{"__typename":"Order","lines":[{"n":2,"dish":{"name":"Carbonara","id":"dish_carbonara"},"count":2}]},"__typename":"Query"})");
}

TEST_CASE("graphql execution: a record by its id, references as their ids, moments as text") {
	Room room;
	const json order = done(room.run(Room::guest(7), "placeOrder", carbonara(1), "k")).value;
	const std::string node =
	    "query($id: ID!){node(id: $id){id __typename ...on Order{table placedAt} ...on Line{order{id}}}}";
	const json answer = answerOf(room, Room::guest(7), node, {.variables = {{"id", order["id"]}}});
	CHECK(answer["data"]["node"]["__typename"] == "Order");
	CHECK(answer["data"]["node"]["placedAt"] == "2027-01-15T19:30:00Z");
	const json line = server::openRecords(room.store)->query({{"from", "lines"}}).at(0);
	CHECK(answerOf(room, Room::guest(7), node, {.variables = {{"id", line["id"]}}})["data"]["node"]["order"]["id"] ==
	      order["id"]);
	// Another table's order answers as what isn't there, and so does a hidden dish
	const json other = answerOf(room, Room::guest(8), node, {.variables = {{"id", order["id"]}}});
	const json none = answerOf(room, Room::guest(8), node, {.variables = {{"id", "nothing"}}});
	CHECK(other == none);
	CHECK(answerOf(room, Room::guest(8), node, {.variables = {{"id", "dish_secret"}}}) == none);
	CHECK(other["data"]["node"].is_null());
	CHECK(other["errors"][0]["extensions"]["kind"] == "missing");
}

TEST_CASE("graphql execution: a refusal is in the errors, with its place, and leaves the rest of the answer") {
	Room room;
	const json answer = answerOf(room, Room::guest(7), R"(mutation {
		one: placeOrder(input: {lines: [{dish: "dish_carbonara", count: 9}]}) { order { id } }
		two: placeOrder(input: {lines: [{dish: "dish_carbonara", count: 1}]}) { order { total } undo }
		three: placeOrder(input: {lines: [{dish: "dish_secret", count: 1}]}) { undo }
		four: placeOrder(input: {lines: [{dish: "dish_carbonara", count: 21}]}) { undo } })");
	CHECK(answer["data"]["one"].is_null());
	CHECK(answer["data"]["two"]["order"]["total"] == 1400);
	REQUIRE(answer["errors"].size() == 3);
	const json& oversold = answer["errors"][0];
	CHECK(oversold["message"] == "A dish is never ordered when none is left.");
	CHECK(oversold["path"] == json::array({"one"}));
	CHECK(oversold["locations"][0]["line"] == 2);
	CHECK(oversold["extensions"]["kind"] == "rule");
	CHECK(oversold["extensions"]["rule"] == "neverOversell");
	CHECK(oversold["extensions"]["at"] == "input.lines[0].dish");
	CHECK(oversold["extensions"]["instead"]["query"] == "menu");
	CHECK(answer["errors"][1]["extensions"]["kind"] == "missing");
	CHECK(answer["errors"][2]["extensions"]["kind"] == "shape");
	CHECK(answer["errors"][2]["extensions"]["at"] == "input.lines[0].count");
}

TEST_CASE("graphql execution: what was done is taken back with its token") {
	Room room;
	const json placed = answerOf(room, Room::guest(7), "mutation($i: PlaceOrderInput!){placeOrder(input: $i){undo}}",
	                             {.variables = {{"i", carbonara(2)}}});
	const std::string undo = "mutation($t: ID!){undo(token: $t){done}}";
	const Asked token{.variables = {{"t", placed["data"]["placeOrder"]["undo"]}}};
	CHECK(answerOf(room, Room::guest(8), undo, token)["errors"][0]["extensions"]["kind"] == "missing");
	CHECK(answerOf(room, Room::guest(7), undo, token)["data"]["undo"]["done"] == true);
	CHECK(answerOf(room, Room::guest(7), "{tableOrder{id}}")["data"]["tableOrder"].is_null());
}

TEST_CASE("graphql execution: variables that aren't what the operation takes") {
	const std::string place = "mutation($i: PlaceOrderInput!){placeOrder(input: $i){undo}}";
	const auto said = [&](const json& input) { return untried(place, {.variables = {{"i", input}}}).refusal.at; };
	CHECK(untried(place, {}).refusal.at == "variables.i");
	CHECK(untried(place, {.variables = json::array()}).refusal.at == "variables");
	CHECK(said(nullptr) == "variables.i");
	CHECK(said(3) == "variables.i");
	CHECK(said(json::object()) == "variables.i.lines");
	CHECK(said({{"lines", {{{"dish", "a"}, {"count", 1.5}}}}}) == "variables.i.lines[0].count");
	CHECK(said({{"lines", {{{"dish", "a"}, {"count", 3000000000}}}}}) == "variables.i.lines[0].count");
	CHECK(said({{"lines", {{{"dish", true}, {"count", 1}}}}}) == "variables.i.lines[0].dish");
	CHECK(said({{"lines", {{{"dish", "a"}, {"count", 1}, {"more", 1}}}}}) == "variables.i.lines[0]");
	CHECK(untried("query($c: Course){menu(course: $c){id}}", {.variables = {{"c", "main"}}}).refusal.at ==
	      "variables.c");
	CHECK(untried("query A{menu{id}} query B{menu{id}}", {}).refusal.at == "operationName");
	CHECK(untried("query A{menu{id}}", {.operation = "B"}).refusal.at == "operationName");
}

TEST_CASE("graphql execution: the store is asked once for each level, however many records there are") {
	Room room;
	const auto count = std::make_shared<int>(0);
	server::Environment environment = room.environment();
	environment.stores["main"] = std::make_unique<Counting>(server::openRecords(room.store), count);
	server::Server server(server::test::osteria(), std::move(environment));
	const std::string board = "{kitchenBoard{count dish{name} order{table}}}";
	const auto asked = [&] {
		*count = 0;
		Execution execution(ready(board, schemaFor("kitchen")), {});
		execution.ask(server, Room::staff("kitchen"));
		const json answer = execution.answer().toJson();
		REQUIRE_FALSE(answer.contains("errors"));
		return std::pair(answer["data"]["kitchenBoard"].size(), *count);
	};
	room.give("dishes", {{"id", "d"}, {"name", "Soup"}, {"course", "starter"}, {"price", 100}});
	const auto more = [&](int from, int to) {
		for(int i = from; i < to; ++i) {
			const std::string order = "o" + std::to_string(i);
			room.give("orders", {{"id", order}, {"table", i + 1}, {"placedAt", server::test::evening}});
			room.give("lines", {{"order", order},
			                    {"dish", i % 2 == 0 ? "d" : "dish_tiramisu"},
			                    {"price", 700},
			                    {"placedAt", server::test::evening}});
		}
	};
	more(0, 2);
	const auto few = asked();
	more(2, 60);
	const auto many = asked();
	CHECK(few.first == 2);
	CHECK(many.first == 60);
	CHECK(few.second == many.second);
	CHECK(many.second <= 4);
}

TEST_CASE("graphql execution: a schema described by itself is the role's, and no other's") {
	Room room;
	const json guest = answerOf(room, Room::guest(7), R"({
		__schema { queryType { name } mutationType { name fields { name } } subscriptionType { name } directives { name locations args { name defaultValue } }
			types { kind name description specifiedByURL enumValues { name isDeprecated } possibleTypes { name } interfaces { name }
				inputFields { name type { ...T } } fields(includeDeprecated: true) { name args { name type { ...T } } type { ...T } } } }
		dish: __type(name: "Dish") { __typename kind fields { name } }
		none: __type(name: "Member") { name }
	} fragment T on __Type { kind name ofType { kind name ofType { kind name ofType { kind name } } } })");
	REQUIRE_FALSE(guest.contains("errors"));
	CHECK(guest["data"]["none"].is_null());
	CHECK(guest["data"]["dish"]["fields"].dump() ==
	      R"([{"name":"id"},{"name":"name"},{"name":"course"},{"name":"price"},{"name":"photo"}])");
	const json& schema = guest["data"]["__schema"];
	CHECK(schema["queryType"]["name"] == "Query");
	std::map<std::string, json> types;
	for(const json& type : schema["types"]) types[type["name"]] = type;
	CHECK(types.size() == schema["types"].size());
	for(const char* name : {"Dish", "Course", "String", "Boolean", "ID", "Int", "__Type", "__DirectiveLocation"})
		CHECK(types.contains(name));
	CHECK(types["Node"]["possibleTypes"].size() == 3);
	CHECK(types["Dish"]["interfaces"][0]["name"] == "Node");
	CHECK(types["PlaceOrderInput"]["inputFields"][0]["type"]["kind"] == "NON_NULL");
	CHECK(types["PlaceOrderInput"]["inputFields"][0]["type"]["ofType"]["ofType"]["ofType"]["name"] == "PlaceOrderLine");
	CHECK(types["__Type"]["fields"].size() == 11);
	CHECK_FALSE(guest.dump().contains("setPrice"));
	CHECK(answerOf(room, Room::staff("owner"), "{__type(name: \"Member\"){name}}")["data"]["__type"]["name"] ==
	      "Member");
	CHECK(ready("{__schema{types{name}} ...{__typename}}")
	          ->describes(ready("{__schema{types{name}} ...{__typename}}")->document.operations[0]));
	const auto both = ready("{__typename menu{id}}");
	CHECK_FALSE(both->describes(both->document.operations[0]));
}

TEST_CASE("graphql execution: an answer that would be too large is refused") {
	Room room;
	room.give("orders", {{"id", "o"}, {"table", 7}, {"placedAt", server::test::evening}});
	for(int i = 0; i < 600; ++i)
		room.give("lines", {{"order", "o"},
		                    {"dish", "dish_carbonara"},
		                    {"price", 1400},
		                    {"note", std::string(200, 'x')},
		                    {"placedAt", server::test::evening}});
	const auto asked = [&](int times) {
		std::string notes;
		for(int i = 0; i < times; ++i) notes += "n" + std::to_string(i) + ": note ";
		return answerOf(room, Room::guest(7), "{tableOrder{lines{" + notes + "}}}");
	};
	CHECK(asked(5)["data"]["tableOrder"]["lines"].size() == 600);
	const json refused = asked(50);
	CHECK(refused["data"].is_null());
	CHECK(refused["errors"][0]["extensions"]["kind"] == "limit");
}

TEST_CASE("graphql execution: what takes too long together is refused from there on") {
	Room room;
	Execution execution(ready("{a: menu{id} b: menu{id}}"), {.most = std::chrono::milliseconds(-1)});
	execution.ask(room.server, Room::guest(7));
	const json answer = execution.answer().toJson();
	CHECK(answer["data"]["a"].is_null());
	CHECK(answer["errors"][1]["extensions"]["kind"] == "limit");
}

TEST_CASE("graphql execution: nobody signed in is told so, field by field") {
	Room room;
	Execution execution(ready("{menu{id}}"), {});
	execution.ask(room.server, {});
	const json answer = execution.answer().toJson();
	CHECK(answer["data"]["menu"].is_null());
	CHECK(answer["errors"][0]["extensions"]["kind"] == "signIn");
}

} // namespace affresco::graphql
