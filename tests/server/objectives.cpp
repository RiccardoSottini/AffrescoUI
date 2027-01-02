/// @file
/// Rules about measurements (infrastructure/Judging.hpp), and the objectives of a server that runs (RFC 0009
/// section 14.4): what breaks one, who hears of it, and how often.

#include "Infrastructures.hpp"
#include "Served.hpp"

#include <affresco/infrastructure/Judging.hpp>

#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>

using namespace affresco;
using infrastructure::Expectation;
using infrastructure::holds;

namespace {

/// Reads measurements written down. @param known They, by name; a queue's are `waiting tickets`. @return It.
infrastructure::Measuring written(std::map<std::string, double> known) {
	return [known = std::move(known)](const std::string& what, const std::string& name) -> std::optional<double> {
		const auto found = known.find(what == "read" ? name : what + " " + name);
		return found == known.end() ? std::nullopt : std::optional(found->second);
	};
}

/// A rule. @param always Its test, as a document has it. @param never Whether it must not hold. @return It.
Expectation rule(const char* always, bool never = false) {
	return {
	    .name = "rule", .about = "A rule.", .on = "server", .overMs = 0, .always = json::parse(always), .never = never};
}

} // namespace

TEST_CASE("objectives: a rule holds, is broken, or can't be told yet") {
	const Expectation fast = rule(R"(["<=", {"read": "p99.placeOrder"}, 300])");
	CHECK(holds(fast, written({{"p99.placeOrder", 300}})) == true);
	CHECK(holds(fast, written({{"p99.placeOrder", 300.5}})) == false);
	CHECK(holds(fast, written({})) == std::nullopt);
	CHECK(holds(rule(R"(["<", {"read": "failed"}, 1])", true), written({{"failed", 0}})) == false);

	const Expectation noSlower = rule(R"(["<=", {"read": "new.p95.watch"}, ["*", {"read": "old.p95.watch"}, 1.2]])");
	CHECK(holds(noSlower, written({{"new.p95.watch", 12}, {"old.p95.watch", 10}})) == true);
	CHECK(holds(noSlower, written({{"new.p95.watch", 13}, {"old.p95.watch", 10}})) == false);
	CHECK(holds(noSlower, written({{"new.p95.watch", 13}})) == std::nullopt);

	const Expectation either =
	    rule(R"(["or", ["<", ["oldest", {"read": "tickets"}], 60000], ["=", {"read": "calls"}, 0]])");
	CHECK(holds(either, written({{"oldest tickets", 10}})) == true); // the other can't change that
	CHECK(holds(either, written({{"oldest tickets", 70000}})) == std::nullopt);
	CHECK(holds(either, written({{"oldest tickets", 70000}, {"calls", 4}})) == false);
	CHECK(holds(rule(R"(["and", ["not", ["<", 1, 2]], ["<", {"read": "calls"}, 1]])"), written({})) == false);
	CHECK(holds(rule(R"(["<", ["/", 1, {"read": "calls"}], 1])"), written({{"calls", 0}})) == std::nullopt);
	CHECK(holds(rule(R"(["=", ["-", 5, 2, 1], ["-", ["-", 2]]])"), written({})) == true);
}

TEST_CASE("objectives: the example's are read, and hold or break as they say") {
	const infrastructure::Infrastructure aws = infrastructure::test::example("aws");
	const Expectation& waits = aws.expectations().find("ticketsDontWait")->second;
	CHECK(holds(waits, written({{"oldest tickets", 59'999}})) == true);
	CHECK(holds(waits, written({{"oldest tickets", 60'000}})) == false);
}

TEST_CASE("objectives: one that breaks is told once to who listens, a worker that passes it on among them") {
	using namespace affresco::serving;
	const auto changed = [](ServerApp& app, Options& options) {
		json source = server::readServer(std::string(AFFRESCOUI_EXAMPLES) + "/osteria/server/index.server.lisp");
		json& file = source["program"]["kitchen"]["work.lisp"];
		REQUIRE(file.contains("lineReady"));
		file["objectiveBroken"] = "(deftopic objectiveBroken \"A promise about the server is broken.\"\n"
		                          "  :fields {:rule (string) :says (string)} :who [owner])";
		file["passOn"] = "(defworker passOn \"Passes it on.\" :from objectiveBroken :as owner [event]\n"
		                 "  (request \"printer.print\" :with {:ticket event :key (step-key)}))";
		app.program = std::make_shared<const server::Program>(source, "c2");
		auto provided = *options.infrastructure.provided;
		provided.process.workers.emplace_back("passOn");
		provided.objectives = {{.name = "quietEvening",
		                        .about = "Fewer than two orders in an hour.",
		                        .on = "server",
		                        .overMs = 3'600'000,
		                        .always = json::parse(R"(["<", {"read": "calls.placeOrder"}, 2])")},
		                       {.name = "fast", // two orders are too few to say so
		                        .about = "Orders are answered at once.",
		                        .on = "server",
		                        .overMs = 3'600'000,
		                        .always = json::parse(R"(["<", {"read": "p99.placeOrder"}, 0])")}};
		options.infrastructure.provided = std::make_shared<const infrastructure::Provided>(std::move(provided));
	};
	const serving::test::Evening osteria({}, serving::test::usualDishes(), nullptr, nullptr, changed);
	const auto owner = osteria.welcomed({{"token", osteria.owner}, {"client", "kitchen"}});
	owner->say(serving::test::call("watch", 1, {{"topic", "objectiveBroken"}}));
	const auto guest = osteria.guest();
	for(int i = 0; i < 2; ++i) {
		guest->say(serving::test::call(
		    "run", i,
		    {{"command", "placeOrder"}, {"key", "k" + std::to_string(i)}, {"with", server::test::carbonara()}}));
		(void)guest->hear("done");
	}
	const json event = owner->hear("event");
	CHECK(event["topic"] == "objectiveBroken");
	CHECK(event["value"] == json{{"rule", "quietEvening"}, {"says", "Fewer than two orders in an hour."}});
	const auto passed = [&] {
		int count = 0;
		for(const server::OutgoingCall& call : osteria.elsewhere.calls("print"))
			count += call.body.contains("rule") ? 1 : 0;
		return count;
	};
	CHECK(affresco::test::until([&] { return passed() == 1; }));
	std::this_thread::sleep_for(std::chrono::milliseconds(2500)); // it is still broken, which was said
	CHECK(passed() == 1);
}

TEST_CASE("objectives: an event of the server's own is kept like any other, and fits its topic") {
	server::test::Room room;
	CHECK(room.server.publish("nothing", {}).value_or(server::Refusal{}).message.contains("no topic"));
	CHECK(room.server.publish("lineReady", {{"table", "seven"}}));
	CHECK(data::waiting(room.store, server::test::evening, 10).empty());
	CHECK_FALSE(room.server.publish("lineReady", {{"table", 7}, {"dish", "Carbonara"}}));
	const auto kept = data::waiting(room.store, server::test::evening, 10);
	REQUIRE(kept.size() == 1);
	CHECK(kept[0].kind == "topic");
	CHECK(kept[0].body["table"] == 7);
	CHECK(room.heard->wakes == 1);
}
