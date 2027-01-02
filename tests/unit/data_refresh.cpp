/// @file
/// data::Store::refresh(): a query's results brought up to date record by record equal a full read after
/// every kind of write (the differential test over random writes, DataRefresh.hpp), and each rule of when a record is
/// replaced, removed or appended in place, or the query read whole, gives the change it says; LiveQuery tells a
/// change exactly when its results differ; verify mode catches results that aren't the query's.

#include "../Stores.hpp"
#include "DataRefresh.hpp"
#include "Helpers.hpp"

#include <doctest/doctest.h>

#include <cstdint>
#include <string>

using affresco::json;
using affresco::data::DataError;
using affresco::data::LiveQuery;
using affresco::data::ResultChange;
using affresco::data::Store;

namespace {

/// A store of items (refreshModels(2)) with a few records: "1" to "count", all of kind "a", rank i % 10.
/// @param store The store.
/// @param count The records.
void fill(Store& store, int count) {
	static std::int64_t now = 1000;
	store.setClock([] { return now += 10; });
	(void)store.follow(affresco::test::refreshModels(2), "test");
	for(int i = 1; i <= count; ++i)
		(void)store.insert("items", {{"title", "T" + std::to_string(i)}, {"kind", "a"}, {"rank", i % 10}}, "test");
}

/// A query's results and the change number they were read at.
struct Results {
	json value;              ///< The results.
	std::uint64_t since = 0; ///< The store's changes() then.
};

/// Reads a query whole.
/// @param store The store.
/// @param query The query.
/// @return Its results now.
Results readNow(const Store& store, const json& query) { return {store.run(query, "test"), store.changes()}; }

/// Brings results up to date and checks they equal a full read.
/// @param store The store.
/// @param query The query.
/// @param results The results; brought up to date.
/// @return The change.
ResultChange refreshed(const Store& store, const json& query, Results& results) {
	const ResultChange change = store.refresh(query, results.value, results.since, "test");
	CHECK(results.value == store.run(query, "test"));
	results.since = store.changes();
	return change;
}

} // namespace

TEST_CASE("data refresh: after every kind of write, refreshed results equal a full read (seeds of 300 writes)") {
	// 20 seeds, 5 under a sanitizer, which runs them many times slower
	const std::uint32_t seeds = affresco::test::underSanitizer() ? 5 : 20;
	std::size_t followed = 0;
	for(std::uint32_t seed = 1; seed <= seeds; ++seed) {
		std::uint32_t random = seed * 2654435761u;
		affresco::test::RefreshDriver driver([&random](std::uint32_t bound) {
			random = random * 1664525u + 1013904223u; // the same numbers on every platform
			return (random >> 8) % bound;
		});
		std::optional<std::string> failure;
		for(int operation = 0; operation < 300 && !failure; ++operation) failure = driver.step();
		if(!failure) failure = driver.checkAll();
		INFO("seed ", seed);
		CHECK_MESSAGE(!failure, failure.value_or(""));
		followed += driver.followed();
	}
	CHECK(followed > seeds * 500); // most refreshes followed the change record by record, without a full read
}

TEST_CASE("data refresh: nothing written, nothing changes and nothing is read") {
	Store store = affresco::places::openStore();
	fill(store, 3);
	const json query = {{"from", "items"}};
	Results results = readNow(store, query);
	const ResultChange change = refreshed(store, query, results);
	CHECK(change.empty());
	CHECK_FALSE(change.whole);
	(void)store.insert("folders", {{"name", "Elsewhere"}}, "test"); // another collection's write
	CHECK(refreshed(store, query, results).empty());
}

TEST_CASE("data refresh: a field no query reads replaces the record in place") {
	Store store = affresco::places::openStore();
	fill(store, 4);
	const json query = {{"from", "items"}, {"where", {{"kind", "a"}}}, {"sort", {"rank"}}};
	Results results = readNow(store, query);
	(void)store.update("items", "2", {{"title", "Renamed"}}, "test");
	const ResultChange change = refreshed(store, query, results);
	CHECK_FALSE(change.whole);
	CHECK(change.replaced == std::vector<std::size_t>{1}); // rank 2 sorts second
	CHECK(change.removed.empty());
	CHECK(change.inserted.empty());
	CHECK(results.value[1]["title"] == "Renamed");
}

TEST_CASE("data refresh: a record that stops matching is removed, one that starts is appended") {
	Store store = affresco::places::openStore();
	fill(store, 4);
	const json query = {{"from", "items"}, {"where", {{"kind", "a"}}}};
	Results results = readNow(store, query);
	(void)store.update("items", "2", {{"kind", "b"}}, "test");
	ResultChange change = refreshed(store, query, results);
	CHECK_FALSE(change.whole);
	CHECK(change.removed == std::vector<std::size_t>{1});
	CHECK(results.value.size() == 3);

	(void)store.insert("items", {{"title", "New"}, {"kind", "a"}}, "test");
	change = refreshed(store, query, results);
	CHECK_FALSE(change.whole);
	CHECK(change.inserted == std::vector<std::size_t>{3});

	store.remove("items", "1", "test");
	change = refreshed(store, query, results);
	CHECK_FALSE(change.whole);
	CHECK(change.removed == std::vector<std::size_t>{0});
}

TEST_CASE("data refresh: a record that neither matched nor matches changes nothing") {
	Store store = affresco::places::openStore();
	fill(store, 4);
	const json query = {{"from", "items"}, {"where", {{"kind", "b"}}}};
	Results results = readNow(store, query);
	(void)store.update("items", "3", {{"kind", "c"}}, "test"); // a filtered field, but out before and after
	const ResultChange change = refreshed(store, query, results);
	CHECK(change.empty());
	CHECK_FALSE(change.whole);
}

TEST_CASE("data refresh: what can't be followed record by record is read whole") {
	Store store = affresco::places::openStore();
	fill(store, 6);
	SUBCASE("a sort key that moves") {
		const json query = {{"from", "items"}, {"sort", {"rank"}}};
		Results results = readNow(store, query);
		(void)store.update("items", "1", {{"rank", 9}}, "test");
		const ResultChange change = refreshed(store, query, results);
		CHECK(change.whole);
		CHECK_FALSE(change.empty());
	}
	SUBCASE("an insert into a sorted query") {
		const json query = {{"from", "items"}, {"sort", {"rank"}}};
		Results results = readNow(store, query);
		(void)store.insert("items", {{"title", "New"}, {"rank", 0}}, "test");
		CHECK(refreshed(store, query, results).whole);
	}
	SUBCASE("a removal from truncated results") {
		const json query = {{"from", "items"}, {"limit", 3}};
		Results results = readNow(store, query);
		store.remove("items", "2", "test");
		CHECK(refreshed(store, query, results).whole);
	}
	SUBCASE("an insert past an offset") {
		const json query = {{"from", "items"}, {"offset", 2}};
		Results results = readNow(store, query);
		(void)store.insert("items", {{"title", "New"}}, "test");
		CHECK(refreshed(store, query, results).whole);
	}
	SUBCASE("a count") {
		const json query = {{"from", "items"}, {"count", true}};
		Results results = readNow(store, query);
		(void)store.update("items", "1", {{"title", "Same count"}}, "test");
		const ResultChange change = refreshed(store, query, results);
		CHECK(change.whole);
		CHECK(change.empty()); // read whole, and the same
	}
	SUBCASE("the models followed again") {
		const json query = {{"from", "items"}};
		Results results = readNow(store, query);
		(void)store.follow(affresco::test::refreshModels(3), "test");
		const ResultChange change = refreshed(store, query, results);
		CHECK(change.whole);
		CHECK(change.empty()); // no record holds "extra": the same results
	}
	SUBCASE("changes older than the log") {
		const json query = {{"from", "items"}};
		Results results = readNow(store, query);
		for(int i = 0; i < 1100; ++i) (void)store.update("items", "1", {{"title", "T" + std::to_string(i)}}, "test");
		const ResultChange change = refreshed(store, query, results);
		CHECK(change.whole);
		CHECK(change.differs);
		CHECK(change.replaced.empty()); // read whole: no places
		CHECK_FALSE(change.empty());
	}
	SUBCASE("results that aren't a list") {
		const json query = {{"from", "items"}};
		Results results{json::object(), store.changes()};
		CHECK(refreshed(store, query, results).whole);
	}
}

TEST_CASE("data refresh: undo and redo bring the records back in place") {
	Store store = affresco::places::openStore();
	fill(store, 3);
	const json query = {{"from", "items"}};
	Results results = readNow(store, query);
	store.remove("items", "2", "test");
	CHECK(refreshed(store, query, results).removed == std::vector<std::size_t>{1});
	CHECK(store.undo());
	const ResultChange back = refreshed(store, query, results); // its place is before the last: read whole
	CHECK(results.value.size() == 3);
	CHECK_FALSE(back.empty());
	CHECK(store.redo());
	CHECK(refreshed(store, query, results).removed == std::vector<std::size_t>{1});
}

TEST_CASE("data refresh: a malformed query fails as run() does, leaving the results as they were") {
	Store store = affresco::places::openStore();
	fill(store, 2);
	json results = json::array({1, 2});
	CHECK_THROWS_AS((void)store.refresh({{"from", "nothing"}}, results, 0, "test"), DataError);
	CHECK(results == json::array({1, 2}));
}

TEST_CASE("data refresh: verify mode reads every refresh whole and refuses results that aren't the query's") {
	affresco::test::verifyNextRuntimes(true);
	Store store = affresco::places::openStore();
	affresco::test::verifyNextRuntimes(false);
	fill(store, 3);
	const json query = {{"from", "items"}};
	Results results = readNow(store, query);
	(void)store.update("items", "1", {{"title", "Checked"}}, "test");
	CHECK(refreshed(store, query, results).replaced == std::vector<std::size_t>{0});
	json wrong = json::array(); // not what the query gave at that change: refresh can't know, the check can
	try {
		(void)store.refresh(query, wrong, store.changes(), "queries.wrong");
		FAIL("expected the check to refuse");
	} catch(const DataError& error) {
		CHECK(std::string(error.what()).find("queries.wrong: refresh check") != std::string::npos);
	}
}

TEST_CASE("data refresh: a live query tells exactly when its results differ") {
	Store store = affresco::places::openStore();
	fill(store, 3);
	LiveQuery live(store, {{"from", "items"}, {"where", {{"kind", "a"}}}});
	int told = 0;
	(void)live.onResults.connect([&](const json&) { ++told; });
	(void)store.update("items", "1", {{"title", "Told"}}, "test");
	CHECK(told == 1);
	(void)store.update("items", "1", {{"title", "Told"}}, "test"); // the same value: the same results but "updated"
	CHECK(told == 2);
	(void)store.update("items", "2", {{"kind", "c"}}, "test");
	CHECK(told == 3);
	(void)store.update("items", "2", {{"kind", "b"}}, "test"); // out before and after: the same results
	CHECK(told == 3);
	CHECK(live.results() == store.run({{"from", "items"}, {"where", {{"kind", "a"}}}}, "test"));
}
