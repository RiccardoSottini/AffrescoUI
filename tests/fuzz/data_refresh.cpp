/// @file
/// @brief Fuzzes data::Store::refresh() against a full read (modules/data): the input's bytes choose writes of every
/// kind (inserts, updates of filtered, sorted and other fields, removes that release references, batches, undo, redo,
/// the models followed again, archived records restored, CSV imported) to a store, and after each, queries of every
/// shape brought up to date by refresh() must equal what run() reads whole, with a change that describes them
/// (tests/unit/DataRefresh.hpp, which the unit test shares).

#include "../unit/DataRefresh.hpp" // by its path: the unit test's driver, without its test framework
#include "Fuzz.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>

/// @brief libFuzzer's entry point: the input's bytes choose writes to a store, each one's queries held to a full read.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	std::size_t read = 0;
	const auto pick = [&](std::uint32_t bound) -> std::uint32_t {
		if(read >= size) return 0;
		return data[read++] % bound;
	};
	affresco::test::RefreshDriver driver(pick);
	for(int operation = 0; read < size && operation < 400; ++operation)
		if(const std::optional<std::string> failure = driver.step()) {
			std::fputs((*failure + "\n").c_str(), stderr);
			affresco::fuzz::broken("refresh() equals a full read");
		}
	if(const std::optional<std::string> failure = driver.checkAll()) {
		std::fputs((*failure + "\n").c_str(), stderr);
		affresco::fuzz::broken("refresh() equals a full read");
	}
	return 0;
}
