#pragma once

/// @file
/// A small program's names, a clock that moves when told and ids in a fixed order, for the telemetry tests.

#include <affresco/telemetry/MemorySink.hpp>
#include <affresco/telemetry/Telemetry.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace telemetry_test {

using namespace affresco::telemetry;

constexpr std::int64_t second = 1'000'000'000;           ///< A second, in nanoseconds.
constexpr std::int64_t evening = 1'800'041'464 * second; ///< 2027-01-15T19:31:04Z, when the tests begin.

/// The names of a restaurant's server. @param commit The commit it was built from. @return Them.
inline ProgramNames restaurant(std::string commit = "9f2c41d0") {
	ProgramNames names;
	names.server = "osteria";
	names.commit = std::move(commit);
	names.roles = {"guest", "cook", "owner"};
	names.served = {Binding::live, Binding::http};
	names.privateFields = {"phone"};
	const std::string orders = "server/orders/controller.lisp";
	names.definitions = {
	    {Sort::command,
		 "",
		 "placeOrder",
		 "Adds dishes to the table's open order and sends them to the kitchen.",
		 orders,
		 {"kitchenHours", "ownTable", "neverOversell"}},
	    {Sort::query, "", "tableOrder", "The table's open order.", orders, {"ownTable"}},
	    {Sort::query, "", "kitchenBoard", "Every line the kitchen has to cook.", orders, {}},
	    {Sort::middleware,
		 "",
		 "kitchenHours",
		 "The kitchen takes orders from six in the evening until eleven at night.",
		 orders,
		 {}},
	    {Sort::rule, "", "ownTable", "A guest sees and changes only the order of their own table.", orders, {}},
	    {Sort::rule, "", "neverOversell", "A dish is never ordered when none is left.", orders, {}},
	    {Sort::rule, "", "totalsAddUp", "An order's total is the sum of its lines.", orders, {}},
	    {Sort::store, "", "main", "Everything the restaurant keeps.", orders, {}},
	    {Sort::queue, "", "tickets", "The orders waiting to be printed.", orders, {}},
	    {Sort::topic, "", "orderPlaced", "A table placed an order.", orders, {}},
	    {Sort::worker, "", "printTicket", "Prints an order's ticket on the kitchen's printer.", orders, {}},
	    {Sort::connection, "printer", "print", "Prints one ticket.", orders, {}},
	    {Sort::step, "payTable", "charge", "Charges the card.", orders, {}},
	    {Sort::model, "", "assistant", "Answers a guest's words.", orders, {}},
	    {Sort::function,
		 "",
		 "markPaid",
		 "Notes the payment that arrived, and closes the order.",
		 "server/payments/service.lisp",
		 {}}};
	return names;
}

/// What was read. @param reading The reading. @return Its value; -1 for none.
inline double valueOf(const std::optional<Reading>& reading) {
	return reading.value_or(Reading{-1, Unit::count, 0}).value;
}

/// A server's telemetry with nothing real in it.
struct Bench {
	std::int64_t unix = evening;                                         ///< The time, which the test moves.
	std::int64_t steady = 0;                                             ///< The time that never goes back.
	std::uint64_t drawn = 0;                                             ///< How many ids were drawn.
	std::shared_ptr<MemorySink> memory = std::make_shared<MemorySink>(); ///< Where everything goes.
	Telemetry telemetry;                                                 ///< What is tested.
	std::shared_ptr<Program> program;                                    ///< The restaurant's program.

	/// Serves the restaurant. @param options The bounds.
	explicit Bench(Options options = {})
	    : telemetry(options, {[this] { return unix; }, [this] { return steady; }}, [this] { return mixed(++drawn); }) {
		telemetry.add(memory);
		program = serve("9f2c41d0");
	}

	/// Serves the restaurant's program as another commit. @param commit It. @return The program.
	std::shared_ptr<Program> serve(const std::string& commit) {
		return telemetry.serve(std::make_shared<const Vocabulary>(restaurant(commit)));
	}
	/// Lets time pass. @param nanos Nanoseconds.
	void pass(std::int64_t nanos) {
		unix += nanos;
		steady += nanos;
	}
	/// Lets time pass. @param tenths Tenths of a millisecond.
	void tenths(std::int64_t tenths) { pass(tenths * 100'000); }
	/// One of the restaurant's definitions. @param sort What it is. @param name Its name. @param owner Its owner.
	/// @return It.
	[[nodiscard]] Definition the(Sort sort, std::string_view name, std::string_view owner = {}) const {
		return program->vocabulary().find(sort, name, owner);
	}
	/// Begins `placeOrder` as a guest on the live binding. @param in The program. @return The call.
	[[nodiscard]] Call order(const std::shared_ptr<Program>& in) {
		CallStart start;
		start.definition = the(Sort::command, "placeOrder");
		start.role = program->vocabulary().role("guest");
		start.binding = Binding::live;
		return telemetry.begin(in, start);
	}
	/// Runs `placeOrder` from its beginning to its end. @param in The program. @param tenths How long it takes.
	/// @param outcome How it ends.
	void run(const std::shared_ptr<Program>& in, std::int64_t tenths, Outcome outcome = Outcome::done) {
		Call call = order(in);
		this->tenths(tenths);
		call.finish(outcome);
	}
};

/// Records the order of the RFC's trace, and the ticket it has printed. @param bench Where.
inline void placeOneOrder(Bench& bench) {
	std::optional<TraceContext> message;
	const auto timed = [&bench](Call& call, Kind kind, Sort sort, std::string_view name, Outcome outcome,
	                            std::int64_t tenths, std::initializer_list<Number> numbers = {}) {
		OpenSpan span = call.open(kind, bench.the(sort, name));
		bench.tenths(tenths);
		span.outcome(outcome);
		for(const Number& number : numbers) span.number(number.of, number.value);
	};
	CallStart start;
	start.definition = bench.the(Sort::command, "placeOrder");
	start.role = bench.program->vocabulary().role("guest");
	start.binding = Binding::live;
	start.caller = parseTraceparent("00-7c1e4a52d0f84b6e9a3310c5e2b7f4a1-00f067aa0ba902b7-01");
	Call call = bench.telemetry.begin(bench.program, start);
	timed(call, Kind::middleware, Sort::middleware, "kitchenHours", Outcome::passed, 1);
	timed(call, Kind::rule, Sort::rule, "ownTable", Outcome::may, 2);
	timed(call, Kind::store, Sort::store, "main", Outcome::none, 68, {{Count::reads, 3}, {Count::writes, 4}});
	timed(call, Kind::rule, Sort::rule, "neverOversell", Outcome::holds, 1);
	timed(call, Kind::rule, Sort::rule, "totalsAddUp", Outcome::holds, 3);
	timed(call, Kind::journal, Sort::function, "", Outcome::none, 11, {{Count::entry, 4813}});
	call.note(Kind::queue, bench.the(Sort::queue, "tickets"), Outcome::sent, {{Count::messages, 1}});
	message = call.context();
	call.note(Kind::topic, bench.the(Sort::topic, "orderPlaced"), Outcome::sent);
	timed(call, Kind::watch, Sort::query, "tableOrder", Outcome::none, 4, {{Count::watchers, 1}, {Count::bytes, 142}});
	timed(call, Kind::watch, Sort::query, "kitchenBoard", Outcome::none, 3, {{Count::watchers, 1}, {Count::bytes, 96}});
	bench.tenths(49);
	call.finish(Outcome::done);

	start = {};
	start.kind = Kind::worker;
	start.definition = bench.the(Sort::worker, "printTicket");
	start.caller = message;
	start.ours = true;
	Call worker = bench.telemetry.begin(bench.program, start);
	worker.number(Count::tries, 1);
	bench.tenths(70);
	{
		OpenSpan print = worker.open(Kind::connection, bench.the(Sort::connection, "print", "printer"));
		bench.tenths(2050);
		print.outcome(Outcome::done);
		print.number(Count::status, 200);
	}
	worker.finish(Outcome::done);
}

} // namespace telemetry_test
