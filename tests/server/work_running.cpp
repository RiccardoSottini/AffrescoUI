/// @file
/// Work that waits (server/Works.hpp) on the example's program, with a clock that stands still and everything that can
/// go wrong going wrong: a message handed over twice, a process that dies between two steps or inside one, another
/// system that is down (RFC 0009 sections 3.7, 10.5 and 12.7).

#include "Osteria.hpp"

#include <affresco/server/Exchanges.hpp>
#include <affresco/server/WorkCases.hpp>
#include <affresco/server/Works.hpp>
#include <affresco/server/Watched.hpp>
#include <affresco/telemetry/MemorySink.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <thread>

using namespace affresco;
using namespace affresco::server;
using namespace affresco::server::test;

namespace {

/// The files of the example's written answers. @return They.
std::vector<std::string> answerFiles() {
	const std::string folder = std::string(AFFRESCOUI_EXAMPLES) + "/osteria/infrastructure/cases/";
	return {folder + "payments.answers.lisp", folder + "printer.answers.lisp"};
}

/// A payment provider and a printer: a charge with a key it has seen is the same charge.
struct Provider {
	/// Answers a call. @param call It. @return The answer.
	Reply answer(const OutgoingCall& call) {
		const std::string name = call.connection + "." + call.operation;
		calls.push_back(name);
		if(const auto down = failing.find(name); down != failing.end()) {
			if(down->second == 0) throw CallFailed(name + " never answered.", true);
			return {.status = down->second};
		}
		if(before) before(name);
		if(name == "printer.print") return {.status = 204};
		const auto key =
		    std::ranges::find(call.headers, "Idempotency-Key", &std::pair<std::string, std::string>::first);
		REQUIRE(key != call.headers.end());
		(call.operation == "charge" ? charges : refunds).insert(key->second);
		return {.status = 200, .body = R"({"id":"charge_1"})"};
	}
	/// How often an operation was called. @param name It. @return How often.
	[[nodiscard]] std::ptrdiff_t times(const std::string& name) const { return std::ranges::count(calls, name); }

	std::vector<std::string> calls;                      ///< The calls, in order.
	std::set<std::string> charges;                       ///< The charges made, by key.
	std::set<std::string> refunds;                       ///< The refunds made, by key.
	std::map<std::string, int> failing;                  ///< Operations that fail: the status, or 0 for no answer.
	std::function<void(const std::string& name)> before; ///< Runs inside a call.
};

/// Osteria with its work.
struct Kitchen : Room {
	/// Opens it. @param faults What goes wrong. @param program The program.
	explicit Kitchen(Faults faults = {}, std::shared_ptr<const Program> program = osteria())
	    : Room(std::move(program)), works(server, options(faults, "p1")) {}
	/// What a process's work is handed. @param faults What goes wrong. @param process Its name. @return It.
	WorksOptions options(Faults faults, const std::string& process) {
		WorksOptions made;
		made.store = &store;
		made.clock = [this] { return *clock; };
		made.ids = [this, process] { return process + "-" + std::to_string(++claims); };
		ConnectionOptions connections;
		connections.privateHosts = {"printer.local"};
		connections.secret = [](const std::string&) { return "sesame"; };
		made.connections = std::make_shared<const Connections>(
		    std::move(connections), [this](const OutgoingCall& call) { return provider.answer(call); });
		made.source = "https://osteria.example";
		made.faults = faults;
		return made;
	}
	/// A table that ordered, its ticket printed. @return The order.
	std::string ordered() {
		std::string order = done(run(guest(7), "placeOrder", carbonara())).value["id"];
		works.turn();
		provider.calls.clear();
		return order;
	}
	/// Lets a day of tries go by. @param of Whose work. @return The turns it took.
	int settle(Works& of) {
		const std::int64_t until = *clock + 86400000;
		for(int turns = 0; turns < 500; ++turns) {
			if(of.turn() > 0) continue;
			const std::optional<std::int64_t> next = of.nextMessage();
			if(!next || *next > until) return turns;
			*clock = std::max(*clock, *next);
		}
		return 500;
	}
	/// An order's state. @param id The order. @return It.
	std::string stateOf(const std::string& id) {
		return store.get("orders", id).value_or(data::Record{}).fields.value("state", "");
	}

	std::int64_t claims = 0; ///< The ids given.
	Provider provider;       ///< Other systems.
	Works works;             ///< The work.
};

} // namespace

TEST_CASE("a ticket is printed, tried again while the printer is down, then set aside and sent again") {
	Kitchen kitchen;
	(void)done(kitchen.run(Room::guest(7), "placeOrder", carbonara()));
	kitchen.provider.failing["printer.print"] = 503;
	CHECK(kitchen.works.turn() == 2); // the ticket, and the event
	CHECK(kitchen.works.nextMessage() == evening + 5000);
	CHECK(data::waiting(kitchen.store, evening + 5000, 10).front().error == "printer.print answered 503.");
	kitchen.settle(kitchen.works);
	CHECK(kitchen.provider.times("printer.print") == 5);
	CHECK(*kitchen.clock == evening + 5000 + 20000 + 80000 + 320000);
	const std::vector<data::Message> aside = data::setAside(kitchen.store, 10);
	REQUIRE(aside.size() == 1);
	CHECK(aside[0].tries == 5);
	CHECK(aside[0].body["table"] == 7);
	kitchen.provider.failing.clear();
	CHECK(kitchen.works.sendAgain(aside[0].sequence));
	CHECK_FALSE(kitchen.works.sendAgain(aside[0].sequence));
	CHECK(kitchen.works.turn() == 1);
	CHECK(kitchen.provider.times("printer.print") == 6);
	CHECK_FALSE(kitchen.works.nextMessage());
}

TEST_CASE("one table's tickets go in order, and another table's pass them") {
	Kitchen kitchen;
	(void)done(kitchen.run(Room::guest(7), "placeOrder", carbonara(1)));
	(void)done(kitchen.run(Room::guest(7), "placeOrder", carbonara(2)));
	kitchen.provider.failing["printer.print"] = 503;
	(void)kitchen.works.turn();
	CHECK(kitchen.provider.times("printer.print") == 1); // the second waits for the first
	kitchen.provider.failing.clear();
	(void)done(kitchen.run(Room::guest(8), "placeOrder", carbonara(1)));
	(void)kitchen.works.turn();
	CHECK(kitchen.provider.times("printer.print") == 2);
	*kitchen.clock += 5000;
	(void)kitchen.works.turn();
	CHECK(kitchen.provider.times("printer.print") == 4);
}

TEST_CASE("a card is charged once, whatever is handed over twice or stopped") {
	for(int faults = 0; faults < 8; ++faults) {
		CAPTURE(faults);
		Kitchen kitchen({.deliverTwice = (faults & 1) != 0,
		                 .stopBetweenSteps = (faults & 2) != 0,
		                 .stopBeforeKeeping = (faults & 4) != 0});
		const std::string order = kitchen.ordered();
		(void)done(kitchen.run(Room::guest(7), "payBill"));
		CHECK(kitchen.settle(kitchen.works) < 20);
		CHECK(kitchen.provider.charges.size() == 1);
		CHECK(kitchen.provider.refunds.empty());
		CHECK(kitchen.provider.times("payments.charge") == ((faults & 4) != 0 ? 2 : 1)); // with one key
		CHECK(kitchen.stateOf(order) == "paid");
		CHECK(data::setAside(kitchen.store, 10).empty());
		CHECK(kitchen.works.inFlight(*osteria()).empty());
		const auto paid = std::ranges::count(data::runs(kitchen.store, 100), "markPaid", &data::RunNote::command);
		CHECK(paid == 1);
		const bool twice = (faults & 1) != 0; // a receipt is one message, which a printer is handed twice
		CHECK(kitchen.provider.times("printer.print") == (twice ? 2 : 1));
	}
}

TEST_CASE("another process goes on where a dead one stopped") {
	Kitchen kitchen;
	const std::string order = kitchen.ordered();
	(void)done(kitchen.run(Room::guest(7), "payBill"));
	Works second(kitchen.server, kitchen.options({}, "p2"));
	bool stole = false;
	kitchen.provider.before = [&](const std::string& name) {
		if(name != "payments.charge" || stole) return;
		stole = true;
		*kitchen.clock += std::int64_t{10} * 60000; // it hangs past its lease, and the other process takes the message
		const data::Claim claim{.kinds = {"workflow"},
		                        .except = {},
		                        .now = *kitchen.clock,
		                        .until = *kitchen.clock + 1,
		                        .holder = "p2-first"};
		CHECK(data::take(kitchen.store, claim));
	};
	(void)kitchen.works.turn();
	CHECK(stole);
	CHECK(data::stepsOf(kitchen.store, data::waiting(kitchen.store, *kitchen.clock, 10).front().id).empty());
	*kitchen.clock += 1;
	kitchen.settle(second);
	CHECK(kitchen.provider.times("payments.charge") == 2);
	CHECK(kitchen.provider.charges.size() == 1);
	CHECK(kitchen.stateOf(order) == "paid");
}

TEST_CASE("a workflow that fails half-way takes its finished steps back") {
	Kitchen kitchen({.deliverTwice = true, .stopBetweenSteps = true});
	const std::string order = kitchen.ordered();
	(void)done(kitchen.run(Room::guest(7), "payBill"));
	// Meanwhile the owner takes the money at the counter: the order is paid, and never changes again
	(void)done(kitchen.run(Room::staff("owner"), "markPaid", {{"order", order}, {"amount", 2800}}));
	kitchen.settle(kitchen.works);
	CHECK(kitchen.provider.charges.size() == 1);
	CHECK(kitchen.provider.refunds.size() == 1);
	CHECK(*kitchen.provider.refunds.begin() == *kitchen.provider.charges.begin() + ".undo");
	const std::vector<data::Message> aside = data::setAside(kitchen.store, 10);
	REQUIRE(aside.size() == 1);
	CHECK(aside[0].error == "The step paid: A paid order never changes. What it had done was taken back.");
	const std::string before = aside[0].id;
	CHECK(kitchen.works.sendAgain(aside[0].sequence)); // as a new one: the old charge was given back
	kitchen.settle(kitchen.works);
	CHECK(kitchen.provider.charges.size() == 2);
	CHECK(data::setAside(kitchen.store, 10).front().id != before);
}

TEST_CASE("a refund that fails waits for a person, and goes on from there") {
	Kitchen kitchen;
	const std::string order = kitchen.ordered();
	(void)done(kitchen.run(Room::guest(7), "payBill"));
	(void)done(kitchen.run(Room::staff("owner"), "markPaid", {{"order", order}, {"amount", 2800}}));
	kitchen.provider.failing["payments.refund"] = 0;
	kitchen.settle(kitchen.works);
	CHECK(kitchen.provider.times("payments.refund") == 5);
	const data::Message aside = data::setAside(kitchen.store, 10).at(0);
	CHECK(aside.error == "The step charge couldn't be taken back: payments.refund never answered.");
	CHECK(data::stepsOf(kitchen.store, aside.id).size() == 1);
	kitchen.provider.failing.clear();
	CHECK(kitchen.works.sendAgain(aside.sequence));
	kitchen.settle(kitchen.works);
	CHECK(kitchen.provider.refunds.size() == 1);
	CHECK(data::stepsOf(kitchen.store, aside.id).empty());
}

TEST_CASE("a card that is refused isn't tried again, and one with no answer is") {
	Kitchen kitchen;
	(void)kitchen.ordered();
	(void)done(kitchen.run(Room::guest(7), "payBill"));
	kitchen.provider.failing["payments.charge"] = 402;
	kitchen.settle(kitchen.works);
	CHECK(kitchen.provider.times("payments.charge") == 1);
	CHECK(data::setAside(kitchen.store, 10).at(0).error == "The step charge: payments.charge answered 402.");
	kitchen.provider.failing["payments.charge"] = 0;
	(void)done(kitchen.run(Room::guest(7), "payBill"));
	kitchen.settle(kitchen.works);
	CHECK(kitchen.provider.times("payments.charge") == 6);
	CHECK(data::setAside(kitchen.store, 10).at(0).error ==
	      "The step charge: payments.charge never answered. It may have been done all the same: no answer said so.");
}

TEST_CASE("a workflow in flight is known, and stops at a program without its finished step") {
	Kitchen kitchen({.stopBetweenSteps = true});
	(void)kitchen.ordered();
	(void)done(kitchen.run(Room::guest(7), "payBill"));
	(void)kitchen.works.turn(1);
	const std::vector<Flight> flights = kitchen.works.inFlight(*osteria());
	REQUIRE(flights.size() == 1);
	CHECK(flights[0].workflow == "settleBill");
	CHECK(flights[0].finished == std::vector<std::string>{"charge"});
	CHECK(flights[0].goesOn);

	json document = readServer(std::string(AFFRESCOUI_EXAMPLES) + "/osteria/server/index.server.lisp");
	json& text = document["program"]["payments"]["work.lisp"]["settleBill"];
	std::string changed = text;
	changed.replace(changed.find("(step charge"), 12, "(step take  ");
	text = changed;
	const auto next = std::make_shared<const Program>(document, "c2");
	CHECK_FALSE(kitchen.works.inFlight(*next).at(0).goesOn);
	kitchen.server.use(next);
	kitchen.settle(kitchen.works);
	CHECK(kitchen.provider.times("payments.charge") == 1);
	CHECK(data::setAside(kitchen.store, 10).at(0).error == "Its finished step charge isn't in the program any more.");
}

TEST_CASE("a job runs once for each due time, however many processes there are") {
	Kitchen kitchen;
	Works second(kitchen.server, kitchen.options({}, "p2"));
	const auto closed = [&] {
		return std::ranges::count(data::runs(kitchen.store, 1000), "endDay", &data::RunNote::command);
	};
	const std::int64_t three = evening + (7 * 60 + 30) * 60000LL; // 03:00 in UTC
	(void)kitchen.works.turn();
	(void)second.turn();
	CHECK(closed() == 0); // it wasn't there at the last one
	CHECK(kitchen.works.next() == three);
	for(int day = 0; day < 7; ++day) {
		*kitchen.clock = three + day * 86400000LL;
		CHECK(second.turn() + kitchen.works.turn() == 1);
		CHECK(second.turn() + kitchen.works.turn() == 0);
	}
	CHECK(closed() == 7);
	CHECK(kitchen.store.size("days") == 7);
	*kitchen.clock += 3 * 86400000LL + 3600000; // nobody ran for three days
	(void)kitchen.works.turn();
	CHECK(closed() == 8); // the latest one is seen to, late
}

TEST_CASE("an event is told as a CloudEvent, again until the bus takes it") {
	Kitchen kitchen;
	WorksOptions options = kitchen.options({}, "p2");
	std::vector<CloudEvent> events;
	bool down = true;
	options.bus = [&](const CloudEvent& event) {
		if(down) throw std::runtime_error("the bus is down");
		events.push_back(event);
	};
	Works works(kitchen.server, options);
	const Result order = done(kitchen.run(Room::guest(7), "placeOrder", carbonara()));
	(void)works.turn();
	CHECK(events.empty());
	down = false;
	kitchen.settle(works);
	REQUIRE(events.size() == 1);
	const json event = events[0].toJson();
	CHECK(event["specversion"] == "1.0");
	CHECK(event["id"] == std::to_string(order.version));
	CHECK(event["source"] == "https://osteria.example");
	CHECK(event["type"] == "example.osteria.orderPlaced");
	CHECK(event["time"] == "2027-01-15T19:30:00Z");
	CHECK(event["subject"] == order.value["id"]);
	CHECK(event["dataschema"] == "https://osteria.example/contract/topics/orderPlaced");
	CHECK(event["traceparent"].get<std::string>().size() == 55);
	CHECK(event["data"] == json{{"order", order.value["id"]}, {"table", 7}});
	const CloudEvent read = readEvent(event.dump()).value_or(CloudEvent{});
	CHECK(read.toJson() == event);
	CHECK(read.topic() == "orderPlaced");
	for(const char* wrong : {"", "[]", "{}", R"({"specversion":"0.3","id":"1","source":"a","type":"b"})",
	                         R"({"specversion":"1.0","id":"","source":"a","type":"b"})",
	                         R"({"specversion":"1.0","id":1,"source":"a","type":"b"})",
	                         R"({"specversion":"1.0","id":"1","source":"a","type":"b","data_base64":"AA=="})",
	                         R"({"specversion":"1.0","id":"1\n2","source":"a","type":"b"})"})
		CHECK_FALSE(readEvent(wrong));
}

TEST_CASE("without a bus, those who watch a topic here are told") {
	Kitchen kitchen;
	std::vector<json> told;
	std::uint64_t id = 0;
	Request request;
	request.verb = Verb::Watch;
	request.name = "orderPlaced";
	(void)done(kitchen.server.watch(
	    Room::staff("kitchen"), request, "tablet", [&](const Change& change) { told.push_back(change.value); }, id));
	(void)done(kitchen.run(Room::guest(7), "placeOrder", carbonara()));
	(void)kitchen.works.turn();
	REQUIRE(told.size() == 1);
	CHECK(told[0]["table"] == 7);
}

TEST_CASE("one trace follows a press through the queue, the steps and the calls") {
	Kitchen kitchen;
	const auto sink = std::make_shared<telemetry::MemorySink>();
	telemetry::Telemetry telemetry;
	telemetry.add(sink);
	const auto served = telemetry.serve(std::make_shared<const telemetry::Vocabulary>(telemetryNames(*osteria())));
	WorksOptions options = kitchen.options({.deliverTwice = true, .stopBetweenSteps = true}, "p2");
	options.telemetry = &telemetry;
	options.program = served;
	Works works(kitchen.server, options);
	const std::string order = done(kitchen.run(Room::guest(7), "placeOrder", carbonara())).value["id"];
	kitchen.settle(works);
	CHECK(sink->ran(telemetry::Kind::worker, "printTicket") == 2);

	Request request;
	request.verb = Verb::Run;
	request.name = "payBill";
	request.trace = "00-7c1e4a52d0f84b6e9a3310c5e2b7f4a1-b7ad6b7169203331-01";
	(void)done(kitchen.server.call(Room::guest(7), request));
	kitchen.settle(works);
	CHECK(sink->ran(telemetry::Kind::connection, "payments.charge") == 1);
	CHECK(sink->ran(telemetry::Kind::step, "settleBill.charge") == 1);
	std::string trace;
	for(const telemetry::CallText& call : sink->trace("7c1e4a52d0f84b6e9a3310c5e2b7f4a1")) {
		for(const auto& span : call.spans) trace += std::string(word(span.kind)) + " " + span.name + ";";
	}
	CHECK(trace == "step settleBill.charge;connection payments.charge;step settleBill.paid;step settleBill.receipt;"
	               "worker printTicket;connection printer.print;worker printTicket;connection printer.print;");
	CHECK(trace.find(order) == std::string::npos);
	(void)done(kitchen.run(Room::guest(8), "placeOrder", carbonara(1)));
	kitchen.provider.failing["printer.print"] = 503;
	*kitchen.clock += 1;
	(void)works.turn();
	*kitchen.clock += 1;
	(void)works.turn();
	CHECK(telemetry.waiting("tickets").value_or(telemetry::Reading{}).value == 1);
}

TEST_CASE("two processes work on one store while a third takes orders") {
	const std::filesystem::path folder =
	    std::filesystem::temp_directory_path() /
	    ("affrescoui-works-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	std::filesystem::create_directories(folder);
	const std::filesystem::path file = folder / "main.sqlite";
	constexpr int orders = 40;
	std::atomic<int> printed = 0;
	std::atomic<bool> open = true;
	std::string wrong;
	{
		/// One process: a store of its own on the file, and a server.
		struct Process {
			/// Opens it. @param file The file. @param seed Of its ids.
			Process(const std::filesystem::path& file, std::uint64_t seed) : store(file) {
				Environment environment = fixedEnvironment(clock, seed);
				ids = environment.ids;
				environment.stores.emplace("main", openRecords(store));
				environment.observer = heard;
				server = std::make_unique<Server>(osteria(), std::move(environment));
			}
			std::shared_ptr<std::int64_t> clock = std::make_shared<std::int64_t>(evening); ///< The time.
			std::shared_ptr<Heard> heard = std::make_shared<Heard>();                      ///< What it says.
			std::function<std::string()> ids;                                              ///< Its ids.
			data::Store store;                                                             ///< The records.
			std::unique_ptr<Server> server;                                                ///< The server.
		};
		Process counter(file, 1);
		counter.store.insert(
		    "dishes", {{"id", "dish_carbonara"}, {"name", "Carbonara"}, {"course", "main"}, {"price", 1400}}, "test");
		const auto print = [&](std::uint64_t seed) {
			Process process(file, seed);
			WorksOptions options;
			options.store = &process.store;
			options.clock = [&process] { return *process.clock; };
			options.ids = process.ids;
			ConnectionOptions connections;
			connections.anyHost = true;
			options.connections = std::make_shared<const Connections>(connections, [&](const OutgoingCall&) {
				++printed;
				return Reply{.status = 204};
			});
			Works works(*process.server, options);
			while(works.turn(1) > 0 || open) std::this_thread::yield();
		};
		std::thread first(print, 2);
		std::thread second(print, 3);
		for(int i = 0; i < orders; ++i) {
			Request request;
			request.verb = Verb::Run;
			request.name = "placeOrder";
			request.with = carbonara(1);
			const Answer answer = counter.server->call(Room::guest(i + 1), request);
			if(std::holds_alternative<Refusal>(answer)) wrong += counter.heard->failures;
		}
		open = false;
		first.join();
		second.join();
		CHECK(wrong == "");
		CHECK(printed.load() == orders); // no lease ran out, so each ticket was one process's, once
		CHECK(data::waiting(counter.store, evening, 10).empty());
		CHECK(data::setAside(counter.store, 10).empty());
	}
	std::filesystem::remove_all(folder);
}

TEST_CASE("the example's cases of work hold, and its work is safe to run twice and to stop anywhere") {
	const std::vector<Case> cases =
	    readCases(std::string(AFFRESCOUI_EXAMPLES) + "/osteria/server/payments/work.cases.lisp");
	REQUIRE(cases.size() == 2);
	for(const Case& one : cases) {
		const CaseOutcome outcome = playWork(osteria(), one, {.answers = answerFiles()});
		CHECK_MESSAGE(outcome.holds, one.name << ": " << outcome.why);
	}
	const Evidence evidence = twiceAndStopped(osteria(), cases, answerFiles());
	CHECK(evidence.verdict == "sampled");
	CHECK(evidence.line == "2 cases ended the same, no case reaches closeDay");
	CHECK(evidence.reached == std::vector<std::string>{"printTicket", "settleBill"});

	Case wrong = cases.front();
	wrong.expects["calls"]["payments.charge"] = 2;
	CHECK(playWork(osteria(), wrong, {.answers = answerFiles()}).why ==
	      "it expects 2 of payments.charge, and there were 1");
}

TEST_CASE("work that isn't safe to run twice is found") {
	json document = readServer(std::string(AFFRESCOUI_EXAMPLES) + "/osteria/server/index.server.lisp");
	json& worker = document["program"]["kitchen"]["work.lisp"]["printTicket"];
	worker = "(defworker printTicket \"Counts tickets as days, wrongly.\" :from tickets :as owner [ticket]\n"
	         "  (run noteTicket {} :key (str (count data.allTables))))";
	document["program"]["days"]["controller.lisp"]["noteTicket"] =
	    "(defcommand noteTicket \"One more, whoever asks.\" [] (note-ticket))";
	document["program"]["days"]["service.lisp"]["note-ticket"] =
	    R"((defn note-ticket "One more." [] (insert "tables" :fields {:number (+ 1 (count data.allTables))})))";
	document["program"]["days"]["controller.lisp"]["allTables"] = "(defquery allTables \"The tables.\" :from tables)";
	std::shared_ptr<const Program> program;
	try {
		program = std::make_shared<const Program>(document);
	} catch(const ProgramError& error) {
		FAIL(std::string(error.what()));
	}
	const Evidence evidence = twiceAndStopped(
	    program, {readCases(std::string(AFFRESCOUI_EXAMPLES) + "/osteria/server/payments/work.cases.lisp").front()},
	    answerFiles());
	CHECK(evidence.verdict == "broken");
	CHECK(evidence.line.starts_with("\"a bill is charged once, though its message arrives twice\" ends otherwise"));
}
