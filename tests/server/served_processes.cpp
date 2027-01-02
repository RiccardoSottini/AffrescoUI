/// @file
/// Osteria served by several processes at once on one PostgreSQL (serving::Neighbours, RFC 0009 sections 10.6
/// and 12.3): each a whole server of its own here, with its own threads, connections and port. Without a PostgreSQL
/// there is nothing to ask: a SQLite file is one process's.

#include "Served.hpp"

#include "Neighbours.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace affresco::serving {

namespace {

using affresco::test::until;
using test::call;
using test::Evening;
using test::HttpClient;

/// Whether the tests have a store that processes can share. @return true if so.
bool isShared() {
	if(!places::postgresAddress().empty()) return true;
	MESSAGE("not asked: AFFRESCOUI_TEST_POSTGRES names no PostgreSQL");
	return false;
}

/// A process of the example's. @param bindings What it answers. @param works Whether it does the work. @return It.
infrastructure::Process process(std::set<std::string> bindings, bool works) {
	infrastructure::Process made;
	made.name = works ? "workers" : "web";
	made.bindings = std::move(bindings);
	if(works) {
		made.workers = {"printTicket"};
		made.workflows = {"settleBill"};
		made.jobs = {"closeDay"};
	}
	return made;
}

/// An order for table 7. @param id The call's number. @param key Its key. @return The call.
json order(int id, const std::string& key) {
	return call("run", id, {{"command", "placeOrder"}, {"key", key}, {"with", server::test::carbonara()}});
}

} // namespace

TEST_CASE("served processes: what one writes and publishes, the clients of another are told") {
	if(!isShared()) return;
	const Evening one;
	const Evening other({}, test::usualDishes(), nullptr, &one);
	const auto here = one.guest();
	const auto there = other.welcomed({{"code", one.code}}); // what one gave, another knows
	there->say(call("watch", 1, {{"query", "tableOrder"}, {"pull", {"state", "total"}}}));
	CHECK(there->hear("result")["value"].is_null());
	there->say(call("watch", 2, {{"topic", "lineReady"}}));
	here->say(order(1, "k1"));
	const json done = here->hear("done");
	const json change = there->hear("change");
	CHECK(change["patch"][0]["value"]["total"] == 2800);
	CHECK(change["version"] >= done["version"]);

	there->say(order(3, "k1")); // sent again, to another process
	CHECK(there->hear("done")["value"] == done["value"]);

	const auto kitchen = one.kitchen();
	kitchen->say(call("read", 1, {{"query", "kitchenBoard"}, {"pull", {"id"}}}));
	const std::string line = kitchen->hear("result")["value"][0]["id"];
	for(int i = 2; i < 4; ++i) {
		kitchen->say(
		    call("run", i, {{"command", "moveLine"}, {"key", "m" + std::to_string(i)}, {"with", {{"line", line}}}}));
		(void)kitchen->hear("done");
	}
	const json event = there->hear("event");
	CHECK(event["topic"] == "lineReady");
	CHECK(event["value"]["table"] == 7);
}

TEST_CASE("served processes: one answers people, another does the work, and a third only waits") {
	if(!isShared()) return;
	const infrastructure::Process web = process({"live", "http", "graphql"}, false);
	const infrastructure::Process workers = process({}, true);
	const Evening front({}, test::usualDishes(), &web);
	const Evening back({}, test::usualDishes(), &workers, &front);
	const auto guest = front.guest();
	guest->say(order(1, "k1"));
	const json done = guest->hear("done");
	CHECK(until([&] { return back.elsewhere.calls("print").size() == 1; }));
	guest->say(call("run", 2, {{"command", "payBill"}, {"key", "k2"}}));
	(void)guest->hear("done");
	CHECK(until([&] { return back.elsewhere.calls("print").size() == 2; }));
	CHECK(back.elsewhere.calls("charge").size() == 1);
	CHECK(front.elsewhere.calls("charge").empty());
	CHECK(front.elsewhere.calls("print").empty());

	HttpClient client(back.serving->port()); // it answers for its health, and nobody else
	CHECK(client.ask("GET", "/readyz").contains(" 200 "));
	CHECK(client.ask("GET", "/livez").contains(" 200 "));
	CHECK(client.ask("GET", "/.well-known/affrescoui").contains(" 404 "));
	CHECK(client.ask("POST", "/sign-in", "Content-Type: application/json\r\n", "{}").contains(" 404 "));
}

TEST_CASE("served processes: signing out at one ends the session at the others") {
	if(!isShared()) return;
	const Evening one;
	const Evening other({}, test::usualDishes(), nullptr, &one);
	test::Someone here(one.serving->port(), {{"code", one.code}});
	const std::string session = here.hear("welcome")["session"];
	const auto there = other.welcomed({{"session", session}});
	there->say(call("watch", 1, {{"query", "tableOrder"}}));
	(void)there->hear("result");
	here.say({{"type", "signOut"}});
	CHECK(there->hear("refused")["kind"] == "signIn");
}

TEST_CASE("served processes: a grant works at every process, and taken back at one it ends its watches at the others") {
	if(!isShared()) return;
	const Evening one;
	const Evening other({}, test::usualDishes(), nullptr, &one);
	const auto grants = [&](const std::string& path, const json& body) {
		HttpClient client(one.serving->port());
		const std::string answer =
		    client.ask("POST", "/sign-in/grants" + path,
			           "Authorization: Bearer " + one.device() + "\r\nContent-Type: application/json\r\n", body.dump());
		REQUIRE_MESSAGE(answer.starts_with("HTTP/1.1 200"), answer);
		return json::parse(answer.substr(answer.find("\r\n\r\n")));
	};
	const json given = grants("", {{"to", "agent/assistant"}, {"may", {"read", "placeOrder"}}, {"runs", 2}});
	const auto here = one.welcomed({{"code", given["code"]}});
	const auto there = other.welcomed({{"code", given["code"]}}); // signed by one, and it stands at the other
	here->say(order(1, "k1"));
	(void)here->hear("done");
	there->say(order(1, "k2"));
	(void)there->hear("done");
	here->say(order(2, "k3")); // its runs are counted once, wherever they ran
	CHECK(here->hear("refused")["type"] == "refused");

	there->say(call("watch", 3, {{"query", "tableOrder"}, {"pull", {"total"}}}));
	(void)there->hear("result");
	const auto guest = other.guest();
	guest->say(call("watch", 1, {{"query", "tableOrder"}, {"pull", {"total"}}}));
	(void)guest->hear("result");
	(void)grants("/take-back", {{"place", given["place"]}});
	json last;
	for(json heard = there->hear(); !heard.is_null(); heard = there->hear()) last = heard;
	CHECK_MESSAGE(last.value("kind", "") == "signIn", last.dump());
	guest->say(call("read", 2, {{"query", "tableOrder"}})); // whose grant it came from goes on
	CHECK(guest->hear("result")["value"]["total"] == 5600);
}

TEST_CASE("served processes: who loses a role by what one writes, loses at the others what they watched with it") {
	if(!isShared()) return;
	const Evening one;
	const Evening other({}, test::usualDishes(), nullptr, &one);
	const auto cook = other.kitchen();
	cook->say(call("watch", 1, {{"query", "kitchenBoard"}}));
	(void)cook->hear("result");
	data::Store records = one.records();
	{
		data::Unit unit(records);
		records.remove("staff", "staff_ada", "test");
		(void)unit.commit({.command = "leaves"}, {});
	}
	json last;
	for(json heard = cook->hear(); !heard.is_null(); heard = cook->hear()) last = heard;
	CHECK_MESSAGE(last.value("kind", "") == "signIn", last.dump());
}

TEST_CASE("served processes: nobody changes the app while it runs, and what they are told says so") {
	if(!isShared()) return;
	const Evening one;
	ServerApp app = readApp(std::string(AFFRESCOUI_EXAMPLES) + "/osteria");
	Options options;
	options.infrastructure = one.infrastructure;
	options.lines = false;
	REQUIRE_FALSE(options.infrastructure.frozen); // its infrastructure would let them
	CHECK_FALSE(options.infrastructure.mayChange());
	CHECK_THROWS_WITH((void)keysOf(options.infrastructure), doctest::Contains("several processes share"));
	std::vector<std::unique_ptr<Part>> parts = usualParts();
	parts.insert(parts.begin(), changing(app, options.infrastructure));
	const Serving other(app, std::move(options), std::move(parts));
	test::Someone owner(other.port(), {{"token", one.owner}});
	(void)owner.hear("welcome");
	owner.say(call("propose", 1,
	               {{"message", "No desserts."},
	                {"revision", {{"remove", json::array({"/server/program/menu/queries.lisp/menu"})}}}}));
	const json refused = owner.hear("refused");
	CHECK(refused["kind"] == "rule");
	CHECK(refused["message"].get<std::string>().contains("doesn't change while it runs"));
	owner.say(call("read", 2, {{"query", "menu"}}));
	CHECK(owner.hear("result")["value"].size() == 3); // and it goes on
}

TEST_CASE("served processes: people's own spaces are refused by name, and none is kept in one process") {
	if(!isShared()) return;
	const Evening osteria;
	const auto cook = osteria.kitchen();
	cook->say(call("run", 1, {{"command", "kitchen/addPrep"}, {"key", "a"}, {"with", {{"what", "Basil"}}}}));
	CHECK(cook->hear("refused")["message"].get<std::string>().contains("several processes share"));
	for(const char* verb : {"read", "watch"}) {
		cook->say(call(verb, 2, {{"query", "kitchen/toPrepare"}}));
		CHECK(cook->hear("refused")["kind"] == "missing");
	}
	cook->say(call("space", 3, {{"do", "list"}}));
	CHECK(cook->hear("refused")["message"].get<std::string>().contains("several processes share"));
	CHECK_FALSE(std::filesystem::exists(osteria.folder.path / "osteria.spaces"));
}

TEST_CASE("served processes: two dozen orders through two doors are each printed once, and a day is closed once") {
	if(!isShared()) return;
	Evening one;
	Evening other({}, test::usualDishes(), nullptr, &one);
	constexpr int orders = 24;
	const auto place = [&](const Evening& door, int from) {
		const auto guest = door.welcomed({{"code", one.code}});
		for(int i = from; i < orders; i += 2) {
			guest->say(order(i, "k" + std::to_string(i)));
			(void)guest->hear("done");
		}
	};
	std::thread first([&] { place(one, 0); });
	std::thread second([&] { place(other, 1); });
	first.join();
	second.join();
	const auto printed = [&] { return one.elsewhere.calls("print").size() + other.elsewhere.calls("print").size(); };
	CHECK(until([&] { return printed() == orders; }));
	data::Store records = one.records();
	const auto closed = [&] {
		std::size_t days = 0;
		for(const data::JournalEntry& entry : records.journal(1000)) days += entry.collection == "days" ? 1U : 0U;
		return days;
	};
	one.clock += std::int64_t{9} * 3'600'000;
	other.clock += std::int64_t{9} * 3'600'000;
	CHECK(until([&] { return closed() == 1; }));
	std::this_thread::sleep_for(std::chrono::milliseconds(1500)); // the other looks too
	CHECK(closed() == 1);
	CHECK(printed() == orders);
}

TEST_CASE("served processes: a server that stops says that it goes") {
	if(!isShared()) return;
	const Evening one;
	data::Store records = one.records();
	const auto there = [&] { return data::processesOf(records, 0).size(); };
	{
		const Evening other({}, test::usualDishes(), nullptr, &one);
		CHECK(there() == 2);
		CHECK(other.serving->stop());
		HttpClient late(other.serving->port());
		CHECK_FALSE(late.ask("GET", "/readyz").contains(" 200 "));
	}
	CHECK(there() == 1);
}

} // namespace affresco::serving
