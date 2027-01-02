/// @file
/// What a server is handed: the real clock and ids, and fixed ones (Environment.hpp).

#include "affresco/server/Environment.hpp"

#include <chrono>
#include <cstddef>
#include <random>
#include <string_view>
#include <utility>

namespace affresco::server {

namespace {

constexpr std::string_view digits = "0123456789abcdefghijkmnpqrstuvwxyz"; ///< Of ids: easy to read out.
constexpr std::size_t idLength = 16;                                      ///< About 80 bits.

/// An id from a source of random numbers. @param next Gives the next number. @return The id.
std::string idFrom(const std::function<std::uint64_t()>& next) {
	std::string id;
	id.reserve(idLength);
	for(std::size_t i = 0; i < idLength; ++i) id += digits[static_cast<std::size_t>(next() % digits.size())];
	return id;
}

} // namespace

Environment realEnvironment() {
	Environment environment;
	environment.clock = [] {
		return std::chrono::duration_cast<std::chrono::milliseconds>(
		           std::chrono::system_clock::now().time_since_epoch())
		    .count();
	};
	environment.ids = [device = std::make_shared<std::random_device>()] {
		return idFrom([&] { return std::uint64_t{(*device)()}; });
	};
	environment.stopwatch = [] {
		return std::chrono::duration_cast<std::chrono::microseconds>(
		           std::chrono::steady_clock::now().time_since_epoch())
		    .count();
	};
	return environment;
}

Environment fixedEnvironment(std::shared_ptr<const std::int64_t> now, std::uint64_t seed) {
	Environment environment;
	environment.clock = [now = std::move(now)] { return *now; };
	environment.ids = [state = std::make_shared<std::uint64_t>(seed)] {
		return idFrom([&] { // splitmix64: the same on every platform
			std::uint64_t mixed = (*state += 0x9e3779b97f4a7c15U);
			mixed = (mixed ^ (mixed >> 30U)) * 0xbf58476d1ce4e5b9U;
			mixed = (mixed ^ (mixed >> 27U)) * 0x94d049bb133111ebU;
			return mixed ^ (mixed >> 31U);
		});
	};
	return environment;
}

} // namespace affresco::server
