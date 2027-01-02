/// @file
/// Telemetry is bounded: in what it keeps of a second, and in the records and bytes that stay (telemetry::TableSink,
/// and the file `serve` writes it into).

#include "Served.hpp"
#include "TelemetryHelpers.hpp"

#include <TelemetryFile.hpp>

#include <affresco/core/Json.hpp>
#include <affresco/telemetry/TableSink.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace telemetry_test;
using affresco::json;
using affresco::serving::openTelemetry;

namespace {

/// Makes calls of the restaurant. @param bench It. @param outcome How each ends. @param many How many.
void call(Bench& bench, Outcome outcome, int many) {
	for(int i = 0; i < many; ++i) {
		Call one = bench.order(bench.program);
		if(outcome == Outcome::refused) one.refuse(Refusal::rule);
		one.finish(outcome);
	}
}
/// How many calls ended so. @param table Where they are kept. @param outcome How. @return The number.
std::ptrdiff_t ended(const Table& table, std::string_view outcome) {
	TableQuery all;
	all.limit = 100'000;
	return std::ranges::count_if(table.read(tracesTable, all),
	                             [&](const json& record) { return record.at("outcome") == json(outcome); });
}

} // namespace

TEST_CASE("telemetry: of more calls in a second than are all kept, a share is, and every one is counted") {
	Bench bench;
	const std::shared_ptr<Table> table = openTelemetry({});
	TableSink::Bounds bounds;
	bounds.whole = 10;
	bounds.beyond = 5;
	const auto sink = std::make_shared<TableSink>(table, bounds);
	bench.telemetry.add(sink);
	call(bench, Outcome::done, 60);
	call(bench, Outcome::failed, 8); // those that matter more have a share of their own
	bench.telemetry.flush();
	CHECK(ended(*table, "done") == 10 + 50 / 5);
	CHECK(ended(*table, "failed") == 8);
	CHECK(sink->thinned() == 40);
	CHECK(sink->lost() == 0);
	CHECK(valueOf(readMeasure(*table, parseMeasure("calls.placeOrder"), {})) == 68);
	bench.pass(second);
	call(bench, Outcome::done, 10);
	bench.telemetry.flush();
	CHECK(ended(*table, "done") == 30); // the next second begins again
}

TEST_CASE("telemetry: the oldest records go when there are too many, and none for another kind's") {
	Bench bench;
	const std::shared_ptr<Table> table = openTelemetry({});
	TableSink::Bounds bounds;
	bounds.records = 20;
	bench.telemetry.add(std::make_shared<TableSink>(table, bounds));
	call(bench, Outcome::failed, 3);
	call(bench, Outcome::refused, 5);
	bench.telemetry.flush();
	for(int i = 0; i < 10; ++i) {
		bench.pass(second);
		call(bench, Outcome::done, 30);
		call(bench, Outcome::refused, 30);
		bench.telemetry.flush();
		CHECK(ended(*table, "done") == 20);
		CHECK(ended(*table, "refused") == 20);
	}
	CHECK(ended(*table, "failed") == 3);
	TableQuery early;
	early.to = evening / 1'000'000;
	CHECK(table->read(tracesTable, early).size() == 3); // of the first second, only what failed is left
}

TEST_CASE("telemetry: the file stops growing, however many calls there are") {
	const affresco::serving::test::Folder folder;
	const std::filesystem::path file = folder.path / "calls.sqlite";
	const std::shared_ptr<Table> table = openTelemetry(file);
	constexpr std::size_t room = 200'000;
	std::vector<json> records;
	records.reserve(100);
	for(int i = 0; i < 100; ++i) records.push_back({{"at", i}, {"outcome", "done"}, {"spans", std::string(500, 'x')}});
	const auto grow = [&] {
		for(int i = 0; i < 50; ++i) {
			table->append(tracesTable, records);
			table->keepWithin(tracesTable, 1'000'000, room);
		}
		return std::filesystem::file_size(file);
	};
	(void)grow();
	const std::uintmax_t size = grow();
	CHECK(size < 4 * room);
	CHECK(grow() == size);
	CHECK(table->read(tracesTable, {}).size() > 200);
}

TEST_CASE("telemetry: what went wrong matters more than what was refused, and that more than the rest") {
	CHECK(importanceOf({{"outcome", "failed"}}) == Importance::failed);
	CHECK(importanceOf({{"outcome", "setAside"}}) == Importance::failed);
	CHECK(importanceOf({{"outcome", "refused"}}) == Importance::refused);
	CHECK(importanceOf({{"outcome", "done"}}) == Importance::ordinary);
	CHECK(importanceOf({{"level", "error"}}) == Importance::failed);
	CHECK(importanceOf({{"level", "warn"}}) == Importance::refused);
	CHECK(importanceOf({{"level", "info"}}) == Importance::ordinary);
	for(const json& odd : {json(), json(7), json::array({1}), json{{"outcome", 3}}, json{{"level", "loud"}}})
		CHECK(importanceOf(odd) == Importance::ordinary);
}
