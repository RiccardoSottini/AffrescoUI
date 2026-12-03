/// @file
/// @brief The "data" workloads: the data store alone (affresco/data/Store.hpp), no screen and no window.
/// - "data/write/<records>": one record's field that no query filters or sorts on is written, then what a screen
///   reads of the collection is brought up to date: the whole collection (`data.<collection>`) and four lane-shaped
///   queries (a board and a status, sorted by an order), over 400 and 10,000 seeded records.
/// - "data/write-unique/10000": the same with a unique field in the model, which every write checks.
/// - "data/journal/100000": one write to a store whose journal is full (100,000 entries).

#include "Bench.hpp"

#include <affresco/data/Store.hpp>

#include <cstdint>
#include <format>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace affresco::bench {
namespace {

/// @brief The model of the records written: a board, a status and an order the lanes filter and sort on, and text.
/// @param records Seeded records (ids "1" to records).
/// @param unique Whether the model has a unique field ("ref").
/// @return The "models" section.
json modelsOf(std::size_t records, bool unique) {
	json fields = {{"board", {{"type", "enum"}, {"values", {"alpha", "beta", "gamma"}}, {"required", true}}},
	               {"status", {{"type", "integer"}, {"minimum", 0}, {"maximum", 3}, {"required", true}}},
	               {"order", {{"type", "number"}, {"default", 0}}},
	               {"title", {{"type", "string"}, {"required", true}}},
	               {"notes", {{"type", "string"}}}};
	if(unique) fields["ref"] = {{"type", "string"}, {"required", true}, {"unique", true}};
	json seed = json::array();
	std::uint32_t random = 2017; // a linear congruential generator, as engine.cpp's: the same records on every machine
	for(std::size_t i = 0; i < records; ++i) {
		random = random * 1664525u + 1013904223u;
		json record = {{"id", std::to_string(i + 1)},
		               {"board", (random >> 8) % 2 ? "alpha" : "beta"},
		               {"status", static_cast<int>((random >> 12) % 4)},
		               {"order", static_cast<double>((random >> 4) % 100000) / 8.0},
		               {"title", std::format("Record {} of the seed", i + 1)},
		               {"notes", "A few words of notes, the same in every record."}};
		if(unique) record["ref"] = std::format("REF-{}", i + 1);
		seed.push_back(std::move(record));
	}
	return {{"issues", {{"version", 1}, {"fields", std::move(fields)}, {"seed", std::move(seed)}}}};
}

/// @brief The queries a screen of lanes reads: the whole collection, then one per status of a board.
/// @return They.
std::vector<json> lanesQueries() {
	std::vector<json> queries = {json{{"from", "issues"}}};
	for(int status = 0; status < 4; ++status)
		queries.push_back(
		    {{"from", "issues"}, {"where", {{"board", "alpha"}, {"status", status}}}, {"sort", {"order"}}});
	return queries;
}

/// @brief A store and what a screen holds of it, made on the first run (not measured).
struct Records {
	std::unique_ptr<data::Store> store; ///< The store.
	std::vector<json> queries;          ///< The queries read.
	std::vector<json> results;          ///< Their results, as of `changes`.
	std::uint64_t changes = 0;          ///< The store's changes() when the results were read.
	std::size_t records = 0;            ///< The records seeded.
	std::uint64_t written = 0;          ///< Writes so far: each run writes a value of its own.

	/// @brief Makes the store and reads the queries once.
	/// @param count Records to seed.
	/// @param unique Whether the model has a unique field.
	void make(std::size_t count, bool unique) {
		store = std::make_unique<data::Store>();
		(void)store->follow(modelsOf(count, unique), "bench");
		records = count;
		queries = lanesQueries();
		for(const json& query : queries) results.push_back(store->run(query, "bench"));
		changes = store->changes();
	}

	/// @brief Writes one record's title (no query filters or sorts on it), the next record each run.
	void write() {
		const std::string id = std::to_string(written % records + 1);
		(void)store->update("issues", id, {{"title", std::format("Written {}", ++written)}}, "bench");
	}

	/// @brief Brings every query's results up to date, as a screen does after a write (Store::refresh()).
	void bringUpToDate() {
		for(std::size_t i = 0; i < queries.size(); ++i) (void)store->refresh(queries[i], results[i], changes, "bench");
		changes = store->changes();
		if(results.front().size() != records) throw std::logic_error("data: the collection lost records");
	}
};

/// @brief A workload writing a record and bringing the queries up to date.
/// @param name Its name.
/// @param count Records seeded.
/// @param unique Whether the model has a unique field.
/// @return The workload.
Workload writing(std::string name, std::size_t count, bool unique) {
	const auto records = std::make_shared<Records>();
	Workload workload{.name = std::move(name), .unit = "us", .runs = 15};
	workload.prepare = [records, count, unique] {
		if(!records->store) records->make(count, unique);
	};
	workload.step = [records] {
		records->write();
		records->bringUpToDate();
	};
	return workload;
}

/// @brief "data/journal/100000": one write to a store whose journal holds 100,000 entries (its limit).
/// @return The workload.
Workload journalWorkload() {
	const auto records = std::make_shared<Records>();
	Workload workload{.name = "data/journal/100000", .unit = "us", .runs = 9};
	workload.prepare = [records] {
		if(records->store) return;
		records->make(10, false);
		const data::Store::Batch batch(*records->store); // one group: only its first write drops what redo held
		for(std::size_t i = 0; i < data::Limits::journalEntries; ++i) records->write(); // full: the oldest go first
	};
	workload.step = [records] { records->write(); };
	return workload;
}

} // namespace

std::vector<Workload> dataWorkloads(Context& /*context*/) {
	std::vector<Workload> workloads;
	workloads.push_back(writing("data/write/400", 400, false));
	workloads.push_back(writing("data/write/10000", 10000, false));
	workloads.push_back(writing("data/write-unique/10000", 10000, true));
	workloads.push_back(journalWorkload());
	return workloads;
}

} // namespace affresco::bench
