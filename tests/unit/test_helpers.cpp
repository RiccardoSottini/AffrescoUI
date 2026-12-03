/// @file
/// @brief The shared test helpers themselves (Helpers.hpp, HistoryFiles.hpp): a cost that grows with the work, a wait
/// that ends when its condition holds or at its deadline, and temporary folders no other test or process shares.

#include "Helpers.hpp"
#include "HistoryFiles.hpp"

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <thread>

namespace {

/// @brief Work whose cost follows its size: a sum the compiler can't fold away.
/// @param size How many numbers to add.
void addUp(std::size_t size) {
	volatile std::uint64_t sum = 0; // volatile: every addition must run
	for(std::size_t index = 0; index < size; ++index) sum = sum + index;
}

} // namespace

TEST_CASE("test helpers: costOf grows with the work, four times the work costing about four times as much") {
	using affresco::test::costOf;
	const auto cost = [](std::size_t size) { return costOf([&] { addUp(size); }); };
	const double growth = affresco::test::growthBelow(5.0, cost, 4'000'000U);
	CHECK(growth < 5.0);
	CHECK(growth > 3.0);
}

TEST_CASE("test helpers: waitUntil returns as soon as another thread makes the condition hold") {
	std::atomic<bool> flag = false;
	std::thread setter([&] {
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
		flag = true;
	});
	const auto started = std::chrono::steady_clock::now();
	CHECK(affresco::test::waitUntil([&] { return flag.load(); }));
	setter.join();
	// The deadline (30 s, more in a slow build) is a hang guard: the wait ends long before it.
	CHECK(std::chrono::steady_clock::now() - started < std::chrono::seconds(10));
}

TEST_CASE("test helpers: waitUntil gives up at its deadline when the condition never holds") {
	const auto started = std::chrono::steady_clock::now();
	CHECK_FALSE(affresco::test::waitUntil([] { return false; }, 0.05));
	const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
	CHECK(seconds >= affresco::test::timeLimit(0.05));
	if(affresco::test::timedBuild()) CHECK(seconds < 2.0); // a pause is at most 20 ms; 2 s leaves room for a busy machine
}

TEST_CASE("test helpers: temporary folders have names of their own and are gone after") {
	std::filesystem::path first, second;
	{
		const affresco::test::TemporaryFolder one, two;
		first = one.path();
		second = two.path();
		CHECK(first != second);
		CHECK(std::filesystem::is_directory(first));
		CHECK(std::filesystem::is_directory(second));
	}
	CHECK_FALSE(std::filesystem::exists(first));
	CHECK_FALSE(std::filesystem::exists(second));

	std::set<std::filesystem::path> names;
	for(int index = 0; index < 100; ++index) names.insert(affresco::test::uniqueTemporaryPath("affrescoui-helpers-test"));
	CHECK(names.size() == 100U);
}
