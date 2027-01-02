/// @file
/// Measurements: the series a program makes, what rules read of them, and programs that come and go.

#include "TelemetryHelpers.hpp"

#include <doctest/doctest.h>

#include <affresco/core/Json.hpp>

#include <algorithm>
#include <chrono>
#include <string>
#include <string_view>

using namespace telemetry_test;
using std::chrono::hours;
using std::chrono::minutes;

namespace {

/// Finds a series. @param snapshot The measurements. @param metric What is measured. @param labels Its labels, as
/// "name=value name=value". @return Its point, or nullptr.
const Point* series(const Snapshot& snapshot, Metric metric, std::string_view labels) {
	for(const Point& point : snapshot.points) {
		std::string written;
		for(const auto& [name, value] : point.labels)
			written += (written.empty() ? "" : " ") + std::string(name) + "=" + value;
		if(point.metric == metric && written == labels) return &point;
	}
	return nullptr;
}

/// A series' values. @param point Its point, or nullptr. @return Its histogram; an empty one for none.
Histogram histogramOf(const Point* point) { return point ? point->histogram.value_or(Histogram()) : Histogram(); }

} // namespace

TEST_CASE("telemetry: an order and a refused one move the series the RFC names") {
	Bench bench;
	placeOneOrder(bench);
	Call refused = bench.order(bench.program);
	refused.refuse(Refusal::rule, bench.the(Sort::rule, "neverOversell"));
	refused.finish(Outcome::refused);
	bench.program->queued(bench.the(Sort::queue, "tickets"), 1, bench.unix - 3 * second);
	const Snapshot now = bench.telemetry.snapshots().at(0);
	CHECK(now.commit == "9f2c41d0");
	const auto value = [&now](Metric metric, std::string_view labels) {
		const Point* const point = series(now, metric, labels);
		return point ? point->value : -1.0;
	};
	CHECK(value(Metric::calls, "verb=run definition=placeOrder role=guest binding=live outcome=done") == 1);
	CHECK(value(Metric::calls, "verb=run definition=placeOrder role=guest binding=live outcome=refused kind=rule "
	                           "rule=neverOversell") == 1);
	CHECK(value(Metric::connectionCalls, "connection=printer operation=print outcome=done") == 1);
	CHECK(value(Metric::workerTries, "worker=printTicket") == 1);
	CHECK(value(Metric::queueWaiting, "queue=tickets") == 1);
	CHECK(value(Metric::queueOldest, "queue=tickets") == doctest::Approx(3));
	const Point* const took = series(now, Metric::callDuration, "verb=run definition=placeOrder");
	CHECK(histogramOf(took).count() == 2);
	CHECK(histogramOf(took).most() == doctest::Approx(14.2));
	const Point* const patch = series(now, Metric::watchPatch, "query=tableOrder");
	CHECK(histogramOf(patch).sum() == 142);
}

TEST_CASE("telemetry: the number of series is known when the program is built, and never passed") {
	Bench bench;
	const SeriesCount count = seriesOf(bench.program->vocabulary());
	const auto of = [&count](Metric metric) {
		const auto found = std::ranges::find(count.metrics, metric, &std::pair<Metric, std::size_t>::first);
		return found == count.metrics.end() ? std::size_t{0} : found->second;
	};
	// 4 roles with nobody's × 3 bindings with the server's own × (8 plain endings, and one for each refuser):
	// ask, propose, decide; placeOrder with 3 refusers; tableOrder with 1 and kitchenBoard, read and watched; a topic
	CHECK(of(Metric::calls) == 12 * (3 * 8 + 11 + 2 * 9 + 2 * 8 + 8));
	CHECK(of(Metric::connectionCalls) == 4);
	CHECK(of(Metric::workflowSteps) == 3);
	CHECK(of(Metric::modelTokens) == 4);
	const Vocabulary& vocabulary = bench.program->vocabulary();
	for(const std::string_view role : {"", "guest", "cook", "owner"})
		for(const Binding binding : {Binding::inside, Binding::live, Binding::http, Binding::mcp}) // mcp isn't served
			for(int why = 0; why <= static_cast<int>(Refusal::behind); ++why)
				for(const std::string_view rule : {"ownTable", "neverOversell", "totalsAddUp"}) {
					CallStart start;
					start.definition = bench.the(Sort::command, "placeOrder");
					start.role = vocabulary.role(role);
					start.binding = binding;
					Call call = bench.telemetry.begin(bench.program, start);
					call.refuse(static_cast<Refusal>(why), bench.the(Sort::rule, rule));
					call.finish(Outcome::refused);
				}
	const Snapshot now = bench.telemetry.snapshots().at(0);
	CHECK(now.points.size() <= of(Metric::calls));
	double all = 0;
	for(const Point& point : now.points)
		if(point.metric == Metric::calls) all += point.value;
	CHECK(all == 4 * 4 * 7 * 3); // none lost
}

TEST_CASE("telemetry: a histogram's quantiles") {
	Histogram histogram;
	CHECK_FALSE(histogram.quantile(0.5));
	histogram.add(14.2);
	CHECK(histogram.quantile(0.99) == doctest::Approx(14.2));
	Histogram many;
	for(int i = 1; i <= 1000; ++i) many.add(i);
	CHECK(many.quantile(0.5).value_or(0) == doctest::Approx(500).epsilon(0.1));
	CHECK(many.quantile(0.95).value_or(0) == doctest::Approx(950).epsilon(0.1));
	CHECK(many.quantile(0.99).value_or(0) == doctest::Approx(990).epsilon(0.1));
	CHECK(many.quantile(1).value_or(0) == 1000);
	Histogram both = histogram;
	both.add(many);
	CHECK(both.count() == 1001);
	CHECK(both.least() == 1);
	for(const double value : {-1.0, 0.0, 1e12}) both.add(value); // both ends
	CHECK(both.counts().back() == 1);
	CHECK(Histogram::bound(24) == 1);
	CHECK(Histogram::bucketOf(1) == 24); // a bucket holds its own bound
	CHECK(Histogram::bucketOf(1.0001) == 25);
}

TEST_CASE("telemetry: a rule reads its measurement over a stretch of time") {
	Bench bench;
	for(int i = 0; i < 90; ++i) bench.run(bench.program, 100);
	for(int i = 0; i < 10; ++i) bench.run(bench.program, 5000, Outcome::failed);
	const auto read = [&bench](std::string_view name, std::chrono::seconds over) {
		return bench.telemetry.read(parseMeasure(name), over);
	};
	CHECK(valueOf(read("p50.placeOrder", hours(1))) == doctest::Approx(10).epsilon(0.1));
	const Reading p99 = read("p99.placeOrder", hours(24 * 30)).value_or(Reading());
	CHECK(p99.value == doctest::Approx(500).epsilon(0.1));
	CHECK(p99.unit == Unit::milliseconds);
	CHECK(p99.samples == 100);
	CHECK(valueOf(read("failed", hours(1))) == doctest::Approx(0.1));
	CHECK(valueOf(read("failed.placeOrder", hours(1))) == doctest::Approx(0.1));
	CHECK(valueOf(read("done.run", hours(1))) == doctest::Approx(0.9));
	CHECK(read("p95.run", hours(1)));
	CHECK_FALSE(read("p95.watch", hours(1))); // nothing to read it from
	CHECK(valueOf(read("calls.kitchenBoard", hours(1))) == 0);

	bench.pass(3600 * second * 3); // three hours on: out of the last hour, still in the last day
	bench.run(bench.program, 1);
	CHECK(valueOf(read("calls.placeOrder", minutes(30))) == 1);
	CHECK(valueOf(read("calls.placeOrder", hours(6))) == 101);
	bench.pass(3600 * second * 24 * 40); // forty days on: gone
	CHECK(valueOf(read("calls.placeOrder", hours(24 * 30))) == 0);
}

TEST_CASE("telemetry: the oldest message's wait, and how many wait") {
	Bench bench;
	CHECK_FALSE(bench.telemetry.oldest("tickets"));
	const Definition tickets = bench.the(Sort::queue, "tickets");
	bench.program->queued(tickets, 2, bench.unix);
	bench.pass(61 * second); // it goes on waiting though nobody says so
	CHECK(valueOf(bench.telemetry.oldest("tickets")) == doctest::Approx(61000));
	CHECK(valueOf(bench.telemetry.waiting("tickets")) == 2);
	bench.program->queued(tickets, 0, std::nullopt);
	CHECK(valueOf(bench.telemetry.oldest("tickets")) == 0);
}

TEST_CASE("telemetry: a rollout compares the new program with the old, and a month outlives them") {
	Bench bench;
	const auto next = bench.serve("51e02433");
	for(int i = 0; i < 20; ++i) bench.run(bench.program, 20);
	for(int i = 0; i < 10; ++i) bench.run(next, 80, i < 2 ? Outcome::failed : Outcome::done);
	const auto read = [&bench](std::string_view name) { return bench.telemetry.read(parseMeasure(name), hours(1)); };
	CHECK(valueOf(read("new.failed")) == doctest::Approx(0.2));
	CHECK(valueOf(read("old.failed")) == 0);
	CHECK(valueOf(read("old.p95.placeOrder")) == doctest::Approx(2).epsilon(0.1));
	CHECK(valueOf(read("new.p95.run")) == doctest::Approx(8).epsilon(0.1));

	Call last = bench.order(bench.program); // still running when its program is served no more
	bench.program->retire();
	CHECK_FALSE(read("old.failed"));
	CHECK(valueOf(read("new.calls")) == 10);
	bench.telemetry.flush();
	CHECK(bench.telemetry.snapshots().size() == 2);
	last.finish(Outcome::done);
	bench.telemetry.flush();
	CHECK(bench.telemetry.snapshots().size() == 1); // counted into the past
	CHECK(valueOf(read("calls.placeOrder")) == 31);
	const std::vector<Snapshot> left = bench.memory->measurements();
	REQUIRE(left.size() == 2);
	CHECK(histogramOf(series(left[0], Metric::callDuration, "verb=run definition=placeOrder")).count() == 21);
}

TEST_CASE("telemetry: a measurement's name is checked when the program is built") {
	const Vocabulary vocabulary(restaurant());
	for(const std::string_view good : {"p99.placeOrder", "new.failed", "old.p95.watch", "new.refused.placeOrder",
	                                   "p95.printer.print", "calls.printTicket"})
		CHECK_NOTHROW(checkMeasure(parseMeasure(good), vocabulary));
	CHECK(parseMeasure("new.refused.placeOrder").side == Side::fresh);
	for(const std::string_view wrong : {"", "p42.placeOrder", "newer.failed", "new", "placeOrder"})
		CHECK_THROWS_AS((void)parseMeasure(wrong), affresco::DocumentError);
	CHECK_THROWS_AS(checkMeasure(parseMeasure("p99.payEverything"), vocabulary), affresco::DocumentError);
}

TEST_CASE("telemetry: what a model spent, by role") {
	Bench bench;
	CallStart start;
	start.kind = Kind::ask;
	start.role = bench.program->vocabulary().role("guest");
	start.binding = Binding::live;
	Call ask = bench.telemetry.begin(bench.program, start);
	{
		OpenSpan model = ask.open(Kind::model, bench.the(Sort::model, "assistant"));
		model.number(Count::tokens, 1200);
		model.number(Count::costMicros, 3500);
		model.outcome(Outcome::done);
	}
	ask.finish(Outcome::done);
	const Snapshot now = bench.telemetry.snapshots().at(0);
	CHECK(series(now, Metric::modelTokens, "resource=assistant role=guest")->value == 1200);
	CHECK(series(now, Metric::modelCost, "resource=assistant role=guest")->value == doctest::Approx(0.0035));
	CHECK(series(now, Metric::calls, "verb=ask role=guest binding=live outcome=done")->value == 1);
}
