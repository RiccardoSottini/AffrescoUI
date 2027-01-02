/// @file
/// What surrounds the calls: limits of a run, another program in the middle, and the bodies that aren't commands.

#include "Osteria.hpp"

#include <affresco/data/Delivery.hpp>
#include <affresco/data/Unit.hpp>
#include <affresco/server/Zones.hpp>

#include <stdexcept>

using namespace affresco;
using namespace affresco::server;
using namespace affresco::server::test;

namespace {

/// The example with definitions added or changed. @param more Definitions by address. @return The program.
std::shared_ptr<const Program> with(const std::vector<std::pair<std::string, std::string>>& more) {
	json document = readServer(std::string(AFFRESCOUI_EXAMPLES) + "/osteria/server/index.server.lisp");
	for(const auto& [at, text] : more) {
		const json::json_pointer place(at);
		if(text.empty()) document["program"][place.parent_pointer()].erase(place.back());
		else document["program"][place] = text;
	}
	return std::make_shared<const Program>(document, "c2");
}

/// Answers a request with an object that says so, and keeps a workflow's steps.
class Paying final : public Work {
public:
	json request(const std::string& operation, const json& with) override {
		asked.emplace_back(operation, with);
		if(fails == operation) throw std::runtime_error("It is down.");
		return {{"id", "ch_1"}};
	}
	std::optional<json> finished(const std::string& step) override {
		return steps.contains(step) ? std::optional<json>(steps[step]) : std::nullopt;
	}
	void finish(const std::string& step, const json& result) override { steps[step] = result; }
	std::string stepKey(const std::string& step) override { return "settle-1/" + step; }

	std::vector<std::pair<std::string, json>> asked; ///< What was requested.
	json steps = json::object();                     ///< What has finished.
	std::string fails;                               ///< The operation that fails.
};

} // namespace

TEST_CASE("a run has so many operations, and so much time") {
	const auto spin =
	    with({{"/menu/controller.lisp/spin", "(defcommand spin \"Never ends.\" [] (loop [i 0] (recur (+ i 1))))"}});
	Room room(spin);
	const Refusal long_ = refused(room.run(Room::staff("owner"), "spin"));
	CHECK(long_.kind == RefusalKind::Limit);

	Environment environment = room.environment();
	std::int64_t looked = 0;
	environment.stopwatch = [&looked] { return looked += 50000; }; // each look finds 50 ms gone
	Server slow(spin, std::move(environment));
	Request request;
	request.verb = Verb::Run;
	request.name = "spin";
	CHECK(refused(slow.call(Room::staff("owner"), request)).kind == RefusalKind::Limit);
	CHECK(looked < 1000000); // stopped after its 200 ms, long before its operations

	// A store elsewhere that is slow isn't the program's doing
	Environment far = room.environment();
	std::int64_t passed = 0;
	far.stopwatch = [&passed] { return passed += 50000; };
	far.waited = [&passed] { return passed; };
	Server patient(spin, std::move(far));
	CHECK(refused(patient.call(Room::staff("owner"), request)).kind == RefusalKind::Limit);
	CHECK(passed > 1000000); // by its operations
}

TEST_CASE("a text with a character 0 in it is refused, whatever the store could keep") {
	Room room;
	json with = carbonara();
	with["lines"][0]["note"] = std::string("no\0salt", 7);
	CHECK(refused(room.run(Room::guest(7), "placeOrder", with)).kind == RefusalKind::Shape);
	CHECK(refused(room.run(Room::guest(7), "placeOrder", carbonara(), std::string("k\0", 2))).kind ==
	      RefusalKind::Shape);
	(void)done(room.run(Room::guest(7), "placeOrder", carbonara()));
}

TEST_CASE("another program takes over between two calls") {
	Room room;
	std::vector<Change> told;
	std::uint64_t id = 0;
	Request request;
	request.verb = Verb::Watch;
	request.name = "menu";
	(void)done(room.server.watch(Room::guest(7), request, "phone", [&](const Change& c) { told.push_back(c); }, id));
	room.server.use(
	    with({{"/menu/rules.lisp/menuIsOpen",
		       "(defrule menuIsOpen \"Only names.\" :who guest :may [read] :on dishes :when (not it.hidden) "
		       ":fields [name course])"}}));
	REQUIRE(told.size() == 1);
	CHECK_FALSE(told[0].ended);
	CHECK_FALSE(done(room.read(Room::guest(7), "menu")).value[0].contains("price"));

	const json without = room.server.program().document();
	const auto gone = with({{"/menu/controller.lisp/menu", ""},
	                        {"/menu/controller.lisp/menuPage", ""},
	                        {"/menu/rules.lisp/neverOversell", ""},
	                        {"/menu/service.lisp/restock", "(defn restock \"Nothing.\" [] nil)"},
	                        {"/orders/middleware.lisp/kitchenHours", ""},
	                        {"/index.server.lisp/osteria", "(defserver osteria \"A restaurant.\")"}});
	room.server.use(gone);
	REQUIRE(told.size() == 2);
	CHECK(the(told[1].ended).kind == RefusalKind::Behind);
	CHECK(room.server.program().commit() == "c2");
}

TEST_CASE("viewers share a watch only while the program can't tell them apart") {
	for(const char* reads : {"viewer.table", "(get viewer \"table\")"}) {
		Room room(with({{"/menu/controller.lisp/seat",
		                 "(defquery seat \"The viewer's table.\" [] {:table " + std::string(reads) + "})"}}));
		CHECK(done(room.read(Room::guest(7), "seat")).value["table"] == 7);
		Request request;
		request.verb = Verb::Watch;
		request.name = "seat";
		std::uint64_t id = 0;
		CHECK(done(room.server.watch(Room::guest(7), request, "a", [](const Change&) {}, id)).value["table"] == 7);
		CHECK(done(room.server.watch(Room::guest(8), request, "b", [](const Change&) {}, id)).value["table"] == 8);
	}
}

TEST_CASE("a worker requests, and never writes") {
	Room room;
	Paying work;
	WorkCall call;
	call.definition = room.server.program().find("defworker", "printTicket");
	REQUIRE(call.definition);
	call.arguments = {json{{"table", 7}}};
	call.viewer = Server::acting(*call.definition);
	call.key = "m1";
	CHECK(call.viewer.roles == std::vector<std::string>{"kitchen"});
	(void)done(room.server.perform(call, work));
	REQUIRE(work.asked.size() == 1);
	CHECK(work.asked[0].first == "printer.print");
	CHECK(work.asked[0].second == json{{"ticket", {{"table", 7}}}, {"key", "m1"}});
	work.fails = "printer.print";
	CHECK(refused(room.server.perform(call, work)).kind == RefusalKind::Failed);
	Work nothing;
	CHECK(refused(room.server.perform(call, nothing)).kind == RefusalKind::Failed);
}

TEST_CASE("a workflow goes on from its last step, and is taken back") {
	Room room;
	const std::string order = done(room.run(Room::guest(7), "placeOrder", carbonara())).value["id"];
	Paying work;
	WorkCall call;
	call.definition = room.server.program().find("defworkflow", "settleBill");
	REQUIRE(call.definition);
	call.arguments = {order};
	call.viewer = Server::acting(*call.definition);
	call.key = "settle-1";
	const Answer settled = room.said(room.server.perform(call, work));
	(void)done(settled);
	CHECK(work.asked[0].second == json{{"amount", 2800}, {"key", "settle-1/charge"}});
	CHECK(the(room.store.get("orders", order)).fields["state"] == "paid");
	CHECK(work.steps.size() == 3);
	(void)done(room.server.perform(call, work)); // the whole message again
	CHECK(work.asked.size() == 1);

	call.takeBack = "charge";
	(void)done(room.said(room.server.perform(call, work)));
	REQUIRE(work.asked.size() == 2);
	CHECK(work.asked[1].first == "payments.refund");
	CHECK(work.asked[1].second == json{{"charge", "ch_1"}, {"key", "settle-1/charge.undo"}});
}

TEST_CASE("what another process wrote reaches the watches of its models") {
	Room room;
	int told = 0;
	std::uint64_t id = 0;
	Request request;
	request.verb = Verb::Watch;
	request.name = "menu";
	(void)done(room.server.watch(Room::guest(7), request, "a", [&](const Change&) { ++told; }, id));
	room.give("dishes", {{"id", "dish_new"}, {"name", "Amatriciana"}, {"course", "main"}, {"price", 1200}});
	room.server.wrote({"orders"});
	CHECK(told == 0);
	room.server.wrote({"dishes"});
	CHECK(told == 1);
}

TEST_CASE("an agent that acts for someone never sees a private field") {
	Room room;
	room.give("staff", {{"id", "s1"}, {"person", "ana"}, {"name", "Ana Rossi"}, {"role", "owner"}});
	Request request;
	request.node = "s1";
	Viewer owner = Room::staff("owner");
	CHECK(done(room.server.call(owner, request)).value["name"] == "Ana Rossi");
	owner.agent = "helper";
	const json seen = done(room.server.call(owner, request)).value;
	CHECK(seen["role"] == "owner");
	CHECK_FALSE(seen.contains("name"));
}

TEST_CASE("the time on a wall somewhere") {
	CHECK(zoneOffset("UTC", evening) == 0);
	CHECK_FALSE(zoneOffset("Nowhere/Land", evening));
	CHECK_FALSE(zoneOffset("../../etc/passwd", evening));
	CHECK(zoneOffset("Europe/Rome", evening) == 3600);
	CHECK(zoneOffset("Europe/Rome", evening + 180 * std::int64_t{86400000}) == 7200);
	CHECK(wallTime(evening, 3600).hour == 20);
	CHECK(dayStart("2027-01-15") == evening - 19 * std::int64_t{3600000} - 1800000);
	CHECK_FALSE(dayStart("2027-13-15"));
}

TEST_CASE("a unit is kept whole, or not at all") {
	Room room;
	{
		const data::Unit unit(room.store);
		room.give("dishes", {{"id", "d"}, {"name", "D"}, {"course", "main"}, {"price", 1}});
		CHECK_THROWS_AS(data::Unit(room.store), data::DataError);
	}
	CHECK_FALSE(room.store.get("dishes", "d"));
	CHECK(data::versionOf(room.store) == 0);
	data::Unit unit(room.store);
	data::Message message;
	message.kind = "queue";
	message.name = "tickets";
	message.id = "m1";
	message.order = "7";
	message.due = 100;
	CHECK(unit.commit({.command = "x"}, {message}) == 1);
	CHECK(data::waiting(room.store, 99, 10).empty());
	CHECK(data::waiting(room.store, 100, 10).front().version == 1);
}
