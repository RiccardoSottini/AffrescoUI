/// @file
/// One thread serves everybody: what one caller may take of it, by reading, by watching and by a route of the program.

#include "Changed.hpp"
#include "Osteria.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace affresco::server::test {

namespace {

/// A room whose time passes at each look at its stopwatch.
struct Timed : Room {
	/// Opens it. @param each How much passes at each look, in microseconds. @param program The program.
	explicit Timed(std::int64_t each, std::shared_ptr<const Program> program = osteria())
	    : Room(std::move(program)), step(each) {
		Environment made = environment();
		made.stopwatch = [this] { return time += step; };
		timed = std::make_unique<Server>(std::shared_ptr<const Program>(server.running()), std::move(made));
	}
	/// Asks the server whose time passes. @param viewer Who. @param query What. @param with Its arguments.
	/// @param pull What to take. @return The answer.
	Answer ask(const Viewer& viewer, const std::string& query, const json& with = json::object(),
	           const json& pull = nullptr) const {
		return timed->call(viewer, asking(query, with, pull));
	}
	/// A request. @param query The query. @param with Its arguments. @param pull What to take. @return It.
	static Request asking(const std::string& query, const json& with = json::object(), const json& pull = nullptr) {
		Request request;
		request.name = query;
		request.with = with;
		request.pull = pull;
		return request;
	}

	std::int64_t time = 0;         ///< Its stopwatch, in microseconds.
	std::int64_t step;             ///< What a look adds.
	std::unique_ptr<Server> timed; ///< The server.
};

/// An order with a line for table 7. @param room Where.
void order(Room& room) {
	room.give("orders", {{"id", "order_7"}, {"table", 7}, {"state", "open"}, {"placedAt", evening}});
	room.give("lines", {{"id", "line_1"},
	                    {"order", "order_7"},
	                    {"dish", "dish_carbonara"},
	                    {"count", 2},
	                    {"price", 1400},
	                    {"placedAt", evening}});
}

/// One of 255 questions about a table's order. @param bits Which. @return It.
Request part(int bits) {
	const auto some = [&](int from, const std::vector<std::string>& names) {
		json list = json::array();
		for(std::size_t i = 0; i < names.size(); ++i)
			if(((bits >> (from + static_cast<int>(i))) & 1) != 0) list.push_back(names[i]);
		return list;
	};
	json pull = some(0, {"state", "total"});
	json lines = some(2, {"count", "price", "note", "state"});
	lines.push_back({{"dish", some(6, {"name", "price"})}});
	pull.push_back({{"lines", std::move(lines)}});
	return Timed::asking("tableOrder", json::object(), pull);
}

} // namespace

TEST_CASE("fair share: a read names each thing it follows once") {
	Room room;
	order(room);
	const json once = json::parse(R"(["state", {"lines": ["count", {"dish": ["name"]}]}])");
	CHECK(done(room.read(Room::guest(7), "tableOrder", json::object(), once)).value["lines"].size() == 1);
	for(const char* text : {R"([{"lines": ["count"]}, {"lines": ["price"]}])",
	                        R"([{"lines": [{"dish": ["name"]}, {"dish": ["price"]}]}])"}) {
		const Refusal refusal = refused(room.read(Room::guest(7), "tableOrder", json::object(), json::parse(text)));
		CHECK(refusal.kind == RefusalKind::Shape);
		CHECK(refusal.at.starts_with("pull"));
	}
	const json twice = json::parse(R"([{"a": ["b"]}, {"a": ["c"]}])"); // of a query that is code, too
	CHECK(refused(room.read(Room::staff("owner"), "records", {{"model", "orders"}}, twice)).kind == RefusalKind::Shape);
}

TEST_CASE("fair share: a read stops at the run's time, also where no code of the program runs") {
	Timed room(0);
	order(room);
	CHECK(done(room.ask(Room::guest(7), "tableOrder")).value["lines"].size() == 1);
	room.step = 90'000;
	const Refusal slow = refused(room.ask(Room::guest(7), "tableOrder"));
	CHECK(slow.kind == RefusalKind::Limit);
	CHECK(slow.at.empty());
}

TEST_CASE("fair share: a route of the program has the time of a run, and a piece of work has its own") {
	server::test::Edited edited;
	edited.put("menu", "controller.lisp", "slowly",
	           R"((defroute slowly "Goes on and on." :public true :as owner :get "/slowly" []
	             (loop [i 0] (if (< i 200000) (recur (+ i 1)) {:status 200}))))");
	edited.put("menu", "controller.lisp", "tidy",
	           R"((defjob tidy "Goes on and on." :as owner :every "1h" []
	             (loop [i 0] (if (< i 200000) (recur (+ i 1)) nil))))");
	Timed room(0, edited.program());
	Work nothing;
	WorkCall call;
	call.definition = room.server.program().find("defroute", "slowly");
	REQUIRE(call.definition);
	(void)done(room.timed->perform(call, nothing));
	room.step = 50'000;
	CHECK(refused(room.timed->perform(call, nothing)).kind == RefusalKind::Limit);
	call.definition = room.server.program().find("defjob", "tidy");
	call.viewer = Server::acting(*call.definition);
	(void)done(room.timed->perform(call, nothing));
}

TEST_CASE("fair share: watches that ask for the same are asked again once") {
	Room room;
	order(room);
	std::vector<std::string> told;
	std::uint64_t id = 0;
	for(const char* pull :
	    {R"(["state", "total", {"lines": ["count", "price"]}])", R"([{"lines": ["price", "count"]}, "total", "state"])",
	     R"(["total", "total", "state", {"lines": ["count", "price"]}])"}) {
		const Request request = Timed::asking("tableOrder", json::object(), json::parse(pull));
		(void)done(room.server.watch(
		    Room::guest(7), request, "phone", [&](const Change& change) { told.push_back(change.patch.dump()); }, id));
	}
	room.heard->spans.clear();
	(void)done(room.run(Room::guest(7), "placeOrder", carbonara()));
	CHECK(told.size() == 3);
	CHECK(std::ranges::count(room.heard->spans, "watch tableOrder", &Span::name) == 1);
}

TEST_CASE("fair share: one viewer watches so many different things, over all their connections") {
	Room room;
	int begun = 0;
	std::optional<Refusal> last;
	std::uint64_t id = 0;
	for(int i = 1; i < 250 && !last; ++i) {
		const Answer answer =
		    room.server.watch(Room::guest(7), part(i), "phone " + std::to_string(i / 30), [](const Change&) {}, id);
		if(const auto* refusal = std::get_if<Refusal>(&answer)) last = *refusal;
		else ++begun;
	}
	CHECK(the(last).kind == RefusalKind::Limit);
	CHECK(begun == 128);
	(void)done(room.server.watch(Room::guest(7), part(1), "phone", [](const Change&) {}, id)); // no other question
	(void)done(room.server.watch(Room::guest(8), part(200), "another", [](const Change&) {}, id));
	room.server.leave("phone 1");
	(void)done(room.server.watch(Room::guest(7), part(200), "phone", [](const Change&) {}, id));
}

TEST_CASE("fair share: a write is answered before all who watch are told, where that takes long, and all are told") {
	Timed room(0);
	order(room);
	room.timed->tellLater();
	std::vector<json> values(21);
	std::uint64_t id = 0;
	for(int i = 1; i <= 20; ++i) {
		json& value = values.at(static_cast<std::size_t>(i));
		value = done(room.timed->watch(
		                 Room::guest(7), part(i), "phone",
		                 [&value](const Change& change) { value = value.patch(change.patch); }, id))
		            .value;
	}
	const auto behind = [&] { // of what each would read now
		int count = 0;
		for(int i = 1; i <= 20; ++i)
			count +=
			    done(room.server.call(Room::guest(7), part(i))).value == values.at(static_cast<std::size_t>(i)) ? 0 : 1;
		return count;
	};
	CHECK(behind() == 0);
	room.step = 1'000;
	Request request;
	request.verb = Verb::Run;
	request.name = "placeOrder";
	request.with = carbonara();
	(void)done(room.timed->call(Room::guest(7), request));
	const int left = behind();
	CHECK(left > 0);
	CHECK(left < 20);
	const Result joined = done(room.timed->watch(Room::guest(7), part(20), "tablet", [](const Change&) {}, id));
	CHECK(joined.value == done(room.server.call(Room::guest(7), part(20))).value); // whoever comes now isn't behind
	int turns = 0;
	while(room.timed->tellMore() && turns < 100) ++turns;
	CHECK(turns > 0);
	CHECK(turns < 100);
	CHECK(behind() == 0);
}

} // namespace affresco::server::test
