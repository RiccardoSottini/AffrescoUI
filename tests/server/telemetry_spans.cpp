/// @file
/// Spans, trace ids, sampling, and a trace as sentences (modules/shared/telemetry).

#include "TelemetryHelpers.hpp"

#include <doctest/doctest.h>

#include <affresco/core/Json.hpp>

#include <algorithm>
#include <string>
#include <type_traits>
#include <vector>

using namespace telemetry_test;

TEST_CASE("telemetry: a trace reads as sentences, laid out in columns") {
	Bench bench;
	placeOneOrder(bench);
	const std::string expected =
	    R"(trace 7c1e4a52d0f84b6e9a3310c5e2b7f4a1   commit 9f2c41d0   a guest, on the live binding   2027-01-15T19:31:04Z

run placeOrder: Adds dishes to the table's open order and sends them to the kitchen.                done     14.2 ms
  middleware kitchenHours: The kitchen takes orders from six in the evening until eleven at night.  passed    0.1 ms
  rule ownTable: A guest sees and changes only the order of their own table.                        may       0.2 ms
  store main: 3 reads and 4 writes, in one transaction                                                        6.8 ms
  rule neverOversell: A dish is never ordered when none is left.                                    holds     0.1 ms
  rule totalsAddUp: An order's total is the sum of its lines.                                       holds     0.3 ms
  journal: entry 4813                                                                                         1.1 ms
  queue tickets: 1 message                                                                          sent
  topic orderPlaced: A table placed an order.                                                       sent
  watch tableOrder: 1 watcher told, a patch of 142 bytes                                                      0.4 ms
  watch kitchenBoard: 1 watcher told, a patch of 96 bytes                                                     0.3 ms

worker printTicket: Prints an order's ticket on the kitchen's printer.                              done    212 ms   try 1
  connection printer.print: Prints one ticket.                                                      200     205 ms
)";
	const std::vector<CallText> calls = bench.memory->trace("7c1e4a52d0f84b6e9a3310c5e2b7f4a1");
	CHECK(calls.size() == 2);
	CHECK(traceText(calls) == expected);
	const std::vector<CallText> reversed(calls.rbegin(), calls.rend());
	CHECK(traceText(reversed) == expected); // whatever order they were kept in
	CHECK(traceText({}).empty());
	CHECK(bench.memory->ran(Kind::connection, "printer.print") == 1);
}

TEST_CASE("telemetry: a refused call names its rule, and a later call another commit") {
	Bench bench;
	Call call = bench.order(bench.program);
	const std::optional<TraceContext> context = call.context();
	bench.tenths(4);
	call.refuse(Refusal::rule, bench.the(Sort::rule, "neverOversell"));
	call.finish(Outcome::refused);
	bench.pass(second);
	const auto next = bench.serve("51e02433");
	CallStart start;
	start.kind = Kind::worker;
	start.definition = next->vocabulary().find(Sort::worker, "printTicket");
	start.caller = context;
	start.ours = true;
	Call worker = bench.telemetry.begin(next, start);
	bench.pass(12 * second);
	worker.finish(Outcome::setAside);
	const std::string text = traceText(bench.memory->calls());
	CHECK(text.contains("refused     0.4 ms   by neverOversell\n"));
	CHECK(text.contains("set aside  12.0 s   commit 51e02433\n"));
}

TEST_CASE("telemetry: a span can hold only the program's names, fixed words and counts") {
	// Nothing makes a definition or a role from a text, except the program's own vocabulary
	CHECK_FALSE(std::is_constructible_v<Definition, std::string>);
	CHECK_FALSE(std::is_constructible_v<Definition, const char*>);
	CHECK_FALSE(std::is_constructible_v<Definition, std::uint32_t>);
	CHECK_FALSE(std::is_constructible_v<Role, std::string>);
	CHECK(std::is_trivially_copyable_v<SpanRecord>); // no text, no pointer to one that is its own
	const Vocabulary vocabulary(restaurant());
	CHECK_FALSE(vocabulary.find(Sort::command, "order_3f1"));
	CHECK_FALSE(vocabulary.role("table-7"));
	CHECK(vocabulary.name(vocabulary.find(Sort::connection, "print", "printer")) == "printer.print");
	CHECK(vocabulary.name(Definition()).empty());
}

TEST_CASE("telemetry: a program's names are checked when it is built") {
	const auto refused = [](const auto& change) {
		ProgramNames names = restaurant();
		change(names);
		CHECK_THROWS_AS(Vocabulary{std::move(names)}, affresco::DocumentError);
	};
	refused([](ProgramNames& names) { names.definitions.push_back(names.definitions.front()); });
	refused([](ProgramNames& names) { names.definitions[0].name = "place order"; });
	refused([](ProgramNames& names) { names.definitions[0].name.clear(); });
	refused([](ProgramNames& names) { names.definitions[0].refusedBy = {"nobodysRule"}; });
	refused([](ProgramNames& names) { names.commit.assign(200, 'a'); });
	refused([](ProgramNames& names) { names.roles.assign(300, "guest"); });
}

TEST_CASE("telemetry: traceparent is read strictly and written back") {
	const std::string text = "00-7c1e4a52d0f84b6e9a3310c5e2b7f4a1-00f067aa0ba902b7-01";
	const TraceContext context = parseTraceparent(text).value_or(TraceContext());
	CHECK(context.trace.text() == "7c1e4a52d0f84b6e9a3310c5e2b7f4a1");
	CHECK(context.span.text() == "00f067aa0ba902b7");
	CHECK(context.sampled);
	CHECK(traceparent(context) == text);
	CHECK(traceparent(context).size() == traceparentLength);
	const auto later = parseTraceparent("cc-7c1e4a52d0f84b6e9a3310c5e2b7f4a1-00f067aa0ba902b7-fe"); // a later version
	CHECK(later.has_value());
	CHECK_FALSE(later.value_or(TraceContext{{}, {}, true}).sampled);
	for(const std::string_view wrong : {"", "00", "00-7c1e4a52d0f84b6e9a3310c5e2b7f4a1-00f067aa0ba902b7-0",
	                                    "00-7c1e4a52d0f84b6e9a3310c5e2b7f4a1-00f067aa0ba902b7-011",
	                                    "ff-7c1e4a52d0f84b6e9a3310c5e2b7f4a1-00f067aa0ba902b7-01",
	                                    "00-7C1E4A52D0F84B6E9A3310C5E2B7F4A1-00f067aa0ba902b7-01",
	                                    "00-00000000000000000000000000000000-00f067aa0ba902b7-01",
	                                    "00-7c1e4a52d0f84b6e9a3310c5e2b7f4a1-0000000000000000-01",
	                                    "00_7c1e4a52d0f84b6e9a3310c5e2b7f4a1-00f067aa0ba902b7-01",
	                                    "00-7c1e4a52d0f84b6e9a3310c5e2b7f4a1-00f067aa0ba902b7-0g"})
		CHECK_FALSE_MESSAGE(parseTraceparent(wrong), wrong);
}

TEST_CASE("telemetry: a caller's trace is joined, and never decides what is kept") {
	Options options;
	options.sample = 0;
	Bench bench(options);
	CallStart start;
	start.definition = bench.the(Sort::command, "placeOrder");
	start.caller = parseTraceparent("00-7c1e4a52d0f84b6e9a3310c5e2b7f4a1-00f067aa0ba902b7-01");
	for(int i = 0; i < 50; ++i) {
		Call call = bench.telemetry.begin(bench.program, start);
		CHECK(call.trace() == "7c1e4a52d0f84b6e9a3310c5e2b7f4a1");
		CHECK_FALSE(
		    call.context().value_or(TraceContext{{}, {}, true}).sampled); // what is sent on says what this server chose
		call.finish(Outcome::done);
	}
	CHECK(bench.memory->calls().empty());
	bench.telemetry.begin(bench.program, start).finish(Outcome::failed); // one that failed is always kept
	REQUIRE(bench.memory->calls().size() == 1);
	CHECK(bench.memory->calls()[0].caller == "00f067aa0ba902b7");
	start.ours = true; // this server's own message, from a call it chose to keep
	bench.telemetry.begin(bench.program, start).finish(Outcome::done);
	CHECK(bench.memory->calls().size() == 2);
}

TEST_CASE("telemetry: a share of traces is kept") {
	Options options;
	options.sample = 0.1;
	Bench bench(options);
	for(int i = 0; i < 5000; ++i) bench.run(bench.program, 1);
	const std::size_t kept = bench.memory->calls().size();
	CHECK(kept > 400);
	CHECK(kept < 600);
	CHECK(valueOf(bench.telemetry.read(parseMeasure("calls.placeOrder"), std::chrono::hours(1))) ==
	      5000); // all counted
}

TEST_CASE("telemetry: spans past the limit are counted, and memory is used again") {
	Options options;
	options.spans = 4;
	Bench bench(options);
	for(int i = 0; i < 100; ++i) {
		Call call = bench.order(bench.program);
		for(int s = 0; s < 10; ++s) call.open(Kind::rule, bench.the(Sort::rule, "ownTable")).outcome(Outcome::may);
		call.finish(Outcome::done);
	}
	const std::vector<CallText> calls = bench.memory->calls();
	REQUIRE(calls.size() == 100);
	CHECK(calls[7].spans.size() == 4);
	CHECK(calls[7].droppedSpans == 7);
	CHECK(traceText({&calls[7], 1}).contains("  7 more spans past the limit\n"));
	CHECK(bench.telemetry.losses().spans == 700);
	CHECK(bench.telemetry.recordingsMade() == 1);
}

TEST_CASE("telemetry: spans nest, and a call that says nothing has failed") {
	Bench bench;
	{
		Call call = bench.order(bench.program);
		const OpenSpan store = call.open(Kind::store, bench.the(Sort::store, "main"));
		const OpenSpan rule = call.open(Kind::rule, bench.the(Sort::rule, "ownTable"));
		CHECK(call.context().value_or(TraceContext()).span);
		bench.tenths(5);
	}
	const std::vector<CallText> calls = bench.memory->calls();
	REQUIRE(calls.size() == 1);
	CHECK(calls[0].spans[0].outcome == Outcome::failed);
	CHECK(calls[0].spans[1].parent == 0);
	CHECK(calls[0].spans[2].parent == 1);
	CHECK(calls[0].spans[2].duration == 500'000);
}

TEST_CASE("telemetry: a call nobody watches does nothing, and a preview leaves nothing") {
	Bench bench;
	Call nobody;
	nobody.open(Kind::rule).outcome(Outcome::may);
	nobody.log(Level::error, "Nothing hears this.");
	nobody.finish(Outcome::done);
	CHECK_FALSE(nobody.watched());
	CHECK_FALSE(nobody.context());
	CHECK(nobody.trace().empty());

	CallStart start;
	start.definition = bench.the(Sort::command, "placeOrder");
	start.preview = true;
	Call preview = bench.telemetry.begin(bench.program, start);
	preview.log(Level::info, "Said in a preview.");
	CHECK(preview.lines().size() == 1);
	preview.finish(Outcome::failed);
	CHECK(bench.memory->calls().empty());
	CHECK(bench.memory->lines().empty());
	CHECK(valueOf(bench.telemetry.read(parseMeasure("calls"), std::chrono::hours(1))) == 0);
}

TEST_CASE("telemetry: a call's record is read back as it was, and one that isn't a call is refused") {
	Bench bench;
	placeOneOrder(bench);
	const std::vector<CallText> calls = bench.memory->calls();
	std::vector<CallText> back;
	back.reserve(calls.size());
	for(const CallText& call : calls)
		back.push_back(callFrom(affresco::json::parse(toJson(call).dump())).value_or(CallText()));
	CHECK(traceText(back) == traceText(calls));
	const affresco::json good = toJson(calls[0]);
	CHECK(good["definition"] == "placeOrder");
	CHECK(good["milliseconds"] == doctest::Approx(14.2));
	const auto broken = [&good](const auto& change) {
		affresco::json record = good;
		change(record);
		return !callFrom(record);
	};
	CHECK(broken([](affresco::json& record) { record["spans"] = affresco::json::array(); }));
	CHECK(broken([](affresco::json& record) { record["spans"][2]["parent"] = 2; }));
	CHECK(broken([](affresco::json& record) { record["spans"][0]["parent"] = 0; }));
	CHECK(broken([](affresco::json& record) { record["spans"][1]["kind"] = "gossip"; }));
	CHECK(broken([](affresco::json& record) { record["at"] = 9'000'000'000'000'000; }));
	CHECK(broken([](affresco::json& record) { record = "a trace"; }));
}
