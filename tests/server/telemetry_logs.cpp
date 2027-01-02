/// @file
/// Log lines: held until their run ends, without private fields, one JSON object each.

#include "TelemetryHelpers.hpp"

#include <doctest/doctest.h>

#include <affresco/core/Json.hpp>
#include <affresco/telemetry/LineSink.hpp>

#include <memory>
#include <stdexcept>
#include <string>

using namespace telemetry_test;
using affresco::json;

TEST_CASE("telemetry: a line leaves when its run ends, and says how it ended") {
	Bench bench;
	std::string written;
	bench.telemetry.add(std::make_shared<LineSink>([&written](std::string_view text) { written += text; }));
	Call call = bench.order(bench.program);
	bench.pass(480'000'000);
	call.log(Level::info, "A payment arrived.", {{"order", "order_3f1"}, {"amount", 2800}},
	         bench.the(Sort::function, "markPaid"));
	CHECK(written.empty());
	call.finish(Outcome::done);
	CHECK(written == R"({"time":"2027-01-15T19:31:04.480Z","level":"info","message":"A payment arrived.",)"
	                 R"("definition":"markPaid","file":"server/payments/service.lisp","outcome":"done","trace":")" +
	                     bench.memory->calls()[0].trace +
	                     R"(","commit":"9f2c41d0","fields":{"order":"order_3f1","amount":2800}})" + "\n");
	Call refused = bench.order(bench.program);
	refused.log(Level::info, "Nothing was kept.");
	refused.finish(Outcome::refused);
	CHECK(bench.memory->lines().back().outcome == Outcome::refused);
	CHECK(bench.memory->lines().back().definition == "placeOrder");
}

TEST_CASE("telemetry: private fields never leave, at any depth, and a line stays small") {
	Bench bench;
	Call call = bench.order(bench.program);
	call.log(Level::warn, "A guest called.",
	         {{"phone", "+39 1"},
	          {"guest", {{"name", "Ada"}, {"phone", "+39 2"}}},
	          {"all", json::array({{{"phone", "3"}}})}});
	call.log(Level::warn, "Too much.", {{"words", std::string(5000, 'a')}});
	call.log(Level::warn, "Bytes that aren't text: \xff", json::array({1}));
	call.log(Level::debug, "Below the level.");
	const std::string shown = oneLineText(toJson(call.lines().at(0)));
	CHECK_FALSE(shown.contains("phone"));
	CHECK(shown.contains(R"("guest":{"name":"Ada"})"));
	CHECK(call.lines().at(1).fields == json{{"tooLarge", true}});
	CHECK_NOTHROW((void)oneLineText(toJson(call.lines().at(2))));
	CHECK(call.lines().size() == 3);
	for(int i = 0; i < 100; ++i) call.log(Level::info, "Again.");
	CHECK(call.lines().size() == 64);
	call.finish(Outcome::done);
	CHECK(bench.telemetry.losses().lines == 39);
}

TEST_CASE("telemetry: the server's own lines, and a mark for a change") {
	Bench bench;
	bench.telemetry.say(Level::error, "A start was refused.", {{"secret", "paymentsKey"}}, "9f2c41d0");
	bench.telemetry.mark(Change::revert, "51e02433");
	const std::vector<LogLine> lines = bench.memory->lines();
	REQUIRE(lines.size() == 2);
	CHECK(oneLineText(toJson(lines[0])) == R"({"time":"2027-01-15T19:31:04.000Z","level":"error",)"
	                                       R"("message":"A start was refused.","commit":"9f2c41d0",)"
	                                       R"("fields":{"secret":"paymentsKey"}})");
	CHECK(toJson(lines[1])["event"] == "revert");
}

TEST_CASE("telemetry: a sink that throws loses its own, and the call goes on") {
	/// A disk that is full.
	class Broken final : public Sink {
	public:
		void record(const CallRecord& /*call*/) override { throw std::runtime_error("full"); }
		void line(const LogLine& /*line*/) override { throw std::runtime_error("full"); }
		void measured(const Snapshot& /*snapshot*/) override {}
		void flush(std::int64_t /*unixNanos*/) override {}
	};
	Bench bench;
	bench.telemetry.add(std::make_shared<Broken>());
	Call call = bench.order(bench.program);
	call.log(Level::info, "Said.");
	call.finish(Outcome::done);
	CHECK(bench.memory->calls().size() == 1);
	CHECK(bench.telemetry.losses().sinks == 2);
}
