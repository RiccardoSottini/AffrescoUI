/// @file
/// What every server tells whoever keeps it (server::Program::ownQueries): only them, under their rules, and what the
/// engine itself knows of a server that runs.

#include "Changed.hpp"
#include "Served.hpp"

#include <affresco/contract/Contract.hpp>
#include <affresco/remote/Uses.hpp>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>

namespace affresco::serving {

namespace {

using server::RefusalKind;
using server::test::done;
using server::test::refused;
using server::test::Room;
using test::call;
using test::Evening;

/// Reads one of the owner's queries over the live binding. @param who Who asks. @param query Which.
/// @param with Its arguments. @return Its value, or the refusal.
json asked(test::Someone& who, const std::string& query, const json& with = json::object()) {
	who.say(call("read", 90, {{"query", query}, {"with", with}}));
	json heard = who.hear();
	while(heard.is_object() && heard.value("id", 0) != 90) heard = who.hear(); // a change of the contract, told
	return heard.is_object() && heard["type"] == "result" ? heard["value"] : heard;
}

} // namespace

TEST_CASE("own queries: only who keeps the program is offered them, and a query of the program's takes their name") {
	Room room;
	CHECK(server::test::osteria()->keepers() == std::vector<std::string>{"owner"});
	for(const auto& [name, query] : server::Program::ownQueries()) {
		CHECK_FALSE(query.about.empty());
		CHECK(server::test::osteria()->offers(query, {"owner"}));
		CHECK_FALSE(server::test::osteria()->offers(query, {"guest", "kitchen"}));
		const json with = name == "records" ? json{{"model", "dishes"}} : json::object();
		CHECK(refused(room.read(Room::guest(7), name, with)).kind == RefusalKind::Missing);
		CHECK(contract::contractOf(*server::test::osteria(), "owner").query(name) != nullptr);
		CHECK(contract::contractOf(*server::test::osteria(), "guest").query(name) == nullptr);
	}
	const server::Refusal why = refused(room.read(Room::staff("owner"), "traces")); // nothing here keeps them
	CHECK(why.kind == RefusalKind::Missing);
	CHECK(why.message.contains("traces"));

	server::test::Edited edited;
	edited.put("menu", "controller.lisp", "runs", "(defquery runs \"The runs of the ski school.\" [] :blue)");
	Room skiing(edited.program());
	CHECK(done(skiing.read(Room::staff("owner"), "runs")).value == "blue");
}

TEST_CASE("own queries: records are read under the rules, at most so many, and what is private stays so for an agent") {
	Room room;
	const json dishes = done(room.read(Room::staff("owner"), "records", {{"model", "dishes"}})).value;
	CHECK(dishes.size() == 3);
	CHECK(done(room.read(Room::staff("owner"), "records", {{"model", "dishes"}, {"limit", 2}})).value.size() == 2);
	CHECK(refused(room.read(Room::staff("owner"), "records", {{"model", "dishes"}, {"limit", 201}})).kind ==
	      RefusalKind::Shape);
	CHECK(refused(room.read(Room::staff("owner"), "records")).kind == RefusalKind::Shape);
	CHECK(refused(room.read(Room::staff("owner"), "records", {{"model", "sqlite_master"}})).kind ==
	      RefusalKind::Missing);

	server::test::Edited edited;
	edited.replace("menu", "models.lisp", "dishes", ":left (", ":secret (string :private true)\n           :left (");
	Room hidden(edited.program());
	hidden.give("dishes", {{"id", "dish_x"}, {"name", "X"}, {"course", "main"}, {"price", 1}, {"secret", "s3cr3t"}});
	server::Viewer owner = Room::staff("owner");
	CHECK(done(hidden.read(owner, "records", {{"model", "dishes"}})).value.dump().contains("s3cr3t"));
	owner.agent = "assistant";
	CHECK_FALSE(done(hidden.read(owner, "records", {{"model", "dishes"}})).value.dump().contains("s3cr3t"));
}

TEST_CASE("the Console: its contract names what every server tells whoever keeps it, and nothing of any one") {
	contract::Contract every = contract::contractOf(*server::test::osteria(), "owner");
	every.server = "server";
	every.role = "keeper";
	every.commit.clear();
	every.models.clear();
	every.commands.clear();
	every.topics.clear();
	every.rules.clear();
	every.ask = false;
	std::erase_if(every.queries,
	              [](const contract::Query& query) { return !server::Program::ownQueries().contains(query.name); });
	std::ifstream file(std::string(AFFRESCOUI_EXAMPLES) + "/console/console.contract.lisp", std::ios::binary);
	const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	REQUIRE(!text.empty());
	CHECK_MESSAGE(contract::read(text) == every, contract::write(every));
}

TEST_CASE("own queries, served: who ran what, how it went, what waits, who uses what") {
	const Evening evening({}, test::usualDishes(), true);
	remote::Uses uses;
	uses.read("menu", nullptr);
	const auto guest = evening.welcomed({{"code", evening.code}, {"uses", uses.hash()}});
	guest->say(call("run", 1, {{"command", "placeOrder"}, {"key", "k1"}, {"with", server::test::carbonara()}}));
	(void)guest->hear("done");
	guest->say(call("uses", 2, {{"hash", uses.hash()}, {"uses", uses.toJson()}}));
	(void)guest->hear("done");
	CHECK(asked(*guest, "runs")["kind"] == "missing");

	const auto owner = evening.welcomed({{"token", evening.owner}, {"client", "console"}});
	const json runs = asked(*owner, "runs");
	REQUIRE(runs.is_array());
	const auto ran = std::ranges::find(runs, json("placeOrder"), [](const json& run) { return run["command"]; });
	REQUIRE(ran != runs.end());
	CHECK((*ran)["viewer"] == "table-7");
	CHECK((*ran)["wrote"] == true);
	CHECK_FALSE(ran->contains("result"));

	const json contract = asked(*owner, "contract");
	CHECK(contract["role"] == "owner");
	CHECK(contract.dump().contains("ownerRunsThePlace"));
	const json clients = asked(*owner, "clients");
	REQUIRE(clients.is_array());
	CHECK(clients.dump().contains("queries.menu"));
	CHECK_FALSE(clients.dump().contains("table-7")); // whoever it is isn't said
	const json measured = asked(*owner, "measurements");
	CHECK_MESSAGE(measured.dump().contains("placeOrder"), measured.dump());

	const std::string assistant =
	    evening.serving->signIn().give({.way = "token", .id = "leo", .to = "agent/assistant"});
	const auto agent = evening.welcomed({{"token", assistant}, {"client", "assistant"}});
	CHECK(asked(*owner, "proposals") == json::array());
	const std::string text = server::test::Edited()
	                             .replace("menu", "models.lisp", "dishes", ":left (",
	                                      ":allergens (list :of (string) :maxItems 14 :default [])\n           :left (")
	                             .text("menu", "models.lisp", "dishes");
	agent->say(call("propose", 3,
	                {{"message", "Dishes say their allergens."},
	                 {"revision", {{"set", {{"/server/program/menu/models.lisp/dishes", text}}}}}}));
	const json proposed = agent->hear("proposed");
	const json waiting = asked(*owner, "proposals");
	REQUIRE(waiting.size() == 1);
	CHECK(waiting[0]["id"] == proposed["proposal"]);
	CHECK(waiting[0]["author"] == "agent/assistant of leo");
	CHECK(waiting[0]["review"]["evidence"].contains("cases"));
	CHECK(asked(*owner, "decisions") == json::array());
}

} // namespace affresco::serving
