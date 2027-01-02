/// @file
/// Telemetry kept as records of a store, and read back (telemetry::TableSink on a real data::Store).

#include "TelemetryHelpers.hpp"

#include <doctest/doctest.h>

#include <affresco/core/Json.hpp>
#include <affresco/data/Store.hpp>
#include <affresco/telemetry/TableSink.hpp>

#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

using namespace telemetry_test;
using affresco::json;

namespace {

/// The tables in a store in memory, as a server keeps them.
class StoreTable final : public Table {
public:
	/// Makes the three collections.
	StoreTable() { store_.follow(tableModels(), "server"); }

	void append(std::string_view collection, const std::vector<json>& records) override {
		if(full) throw std::runtime_error("the disk is full");
		for(const json& record : records) store_.insert(std::string(collection), record, "server");
	}
	[[nodiscard]] std::vector<json> read(std::string_view collection, const TableQuery& query) const override {
		json where = {{"at", {{">=", query.from}, {"<=", query.to}}}};
		if(!query.trace.empty()) where["trace"] = query.trace;
		std::vector<json> found;
		for(const json& record : store_.run({{"from", collection},
		                                     {"where", where},
		                                     {"sort", {{{"field", "at"}, {"descending", true}}}},
		                                     {"limit", query.limit}},
		                                    "telemetry"))
			found.push_back(record);
		return found;
	}
	void forget(std::string_view collection, std::int64_t before) override {
		for(const json& record : store_.run({{"from", collection}, {"where", {{"at", {{"<", before}}}}}}, "telemetry"))
			store_.remove(std::string(collection), record.at("id").get<std::string>(), "server");
	}
	/// Nothing: what these tests keep is small, and the bounds have a test of their own.
	void keepWithin(std::string_view /*collection*/, std::size_t /*records*/, std::size_t /*bytes*/) override {}

	bool full = false; ///< Whether appending fails.

private:
	affresco::data::Store store_; ///< The records, in memory.
};

} // namespace

TEST_CASE("telemetry: a store keeps traces, lines and measurements, and gives them back") {
	Bench bench;
	const auto table = std::make_shared<StoreTable>();
	const auto sink = std::make_shared<TableSink>(table);
	bench.telemetry.add(sink);
	placeOneOrder(bench);
	Call call = bench.order(bench.program);
	call.log(Level::info, "A payment arrived.", {{"amount", 2800}});
	call.finish(Outcome::failed);
	bench.telemetry.flush();

	TableQuery one;
	one.trace = "7c1e4a52d0f84b6e9a3310c5e2b7f4a1";
	CHECK(traceText(readCalls(*table, one)) == traceText(bench.memory->trace(one.trace)));
	CHECK(readCalls(*table, {}).size() == 3);
	REQUIRE(readLines(*table, {}).size() == 1);
	CHECK(readLines(*table, {})[0] == toJson(bench.memory->lines()[0]));

	const auto read = [&table](std::string_view name, const TableQuery& query = {}) {
		return readMeasure(*table, parseMeasure(name), query);
	};
	CHECK(valueOf(read("failed.placeOrder")) == doctest::Approx(0.5));
	CHECK(valueOf(read("p99.placeOrder")) == doctest::Approx(14.2));
	CHECK(valueOf(read("p95.printer.print")) == doctest::Approx(205));
	CHECK(valueOf(readMeasure(*table, parseMeasure("calls"), {}, "another")) == 0);

	bench.telemetry.flush(); // nothing moved
	bench.pass(60 * second);
	bench.run(bench.program, 1000);
	bench.telemetry.flush();
	CHECK(valueOf(read("calls.placeOrder")) == 3); // what moved, not the count so far, is added up
	TableQuery last;
	last.from = bench.unix / 1'000'000 - 1000;
	CHECK(valueOf(read("calls.placeOrder", last)) == 1);
	CHECK(valueOf(read("p50.placeOrder", last)) == doctest::Approx(100).epsilon(0.1));

	bench.pass(172'800 * second); // two days on: they are kept for one
	bench.telemetry.flush();
	CHECK(readCalls(*table, {}).empty());
	CHECK(readLines(*table, {}).empty());
	CHECK(sink->lost() == 0);
}

TEST_CASE("telemetry: what a full table refuses waits, and what is too much is counted") {
	Bench bench;
	const auto table = std::make_shared<StoreTable>();
	TableSink::Bounds bounds;
	bounds.waiting = 5;
	const auto sink = std::make_shared<TableSink>(table, bounds);
	bench.telemetry.add(sink);
	table->full = true;
	for(int i = 0; i < 3; ++i) bench.run(bench.program, 1);
	bench.telemetry.flush();
	CHECK(bench.telemetry.losses().sinks == 1);
	for(int i = 0; i < 4; ++i) bench.run(bench.program, 1);
	table->full = false;
	bench.telemetry.flush();
	CHECK(readCalls(*table, {}).size() == 5);
	CHECK(valueOf(readMeasure(*table, parseMeasure("calls.placeOrder"), {})) == 7);
	CHECK(sink->lost() == 2);
}

TEST_CASE("telemetry: records that somebody else wrote are left out") {
	/// A table whose records anyone wrote.
	class Hostile final : public Table {
	public:
		void append(std::string_view /*collection*/, const std::vector<json>& /*records*/) override {}
		[[nodiscard]] std::vector<json> read(std::string_view /*collection*/,
		                                     const TableQuery& /*query*/) const override {
			return {
			    json(),
			    json(7),
			    json::array({1}),
			    {{"spans", "none"}},
			    {{"line", "{"}},
			    {{"line", std::string(3000, '[')}},
			    {{"metric", "affrescoui.calls"}, {"labels", {{"verb", "run"}, {"outcome", "done"}}}, {"value", 1e300}},
			    {{"metric", "affrescoui.call.duration"},
				 {"labels", {{"verb", "run"}}},
				 {"buckets", {{"900", 3}, {"-1", 3}, {"4", "many"}, {"5", -2}}}}};
		}
		void forget(std::string_view /*collection*/, std::int64_t /*before*/) override {}
		void keepWithin(std::string_view /*collection*/, std::size_t /*records*/, std::size_t /*bytes*/) override {}
	};
	const Hostile table;
	CHECK(readCalls(table, {}).empty());
	CHECK(readLines(table, {}).empty());
	CHECK(valueOf(readMeasure(table, parseMeasure("calls"), {})) == 0);
	CHECK_FALSE(readMeasure(table, parseMeasure("p99"), {}));
}
