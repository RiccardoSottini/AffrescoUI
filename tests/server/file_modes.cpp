/// @file
/// What a server writes is its owner's only: whoever else uses the machine reads none of it.

#include "Parts.hpp"
#include "Served.hpp"

#include <affresco/change/Changes.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace affresco::serving {

#ifndef _WIN32
TEST_CASE("files: the store, the calls, the changes, the keys and the spaces are their owner's only") {
	namespace fs = std::filesystem;
	const test::Evening evening{{}, test::usualDishes(), true};
	REQUIRE_FALSE(giveKey(evening.infrastructure, "leo", change::SigningKey{std::array<std::uint8_t, 32>{9}}.key()));
	constexpr fs::perms others = fs::perms::group_all | fs::perms::others_all;
	std::vector<std::string> seen;
	for(auto at = fs::recursive_directory_iterator(evening.folder.path); at != fs::recursive_directory_iterator();
	    ++at) {
		const fs::perms mode = at->status().permissions();
		if(at->is_directory()) {
			if((mode & others) == fs::perms::none) at.disable_recursion_pending(); // nobody else gets in
			continue;
		}
		seen.push_back(at->path().filename().string());
		CHECK_MESSAGE((mode & others) == fs::perms::none, at->path().string());
	}
	CHECK(seen.size() >= 4); // the store, what stands beside it, its key and the calls
}
#endif

} // namespace affresco::serving
