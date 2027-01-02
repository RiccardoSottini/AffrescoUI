#pragma once

/// @file
/// Whether one condition lets through something another doesn't, decided over every value the comparisons in them can
/// tell apart.

#include <affresco/server/Definition.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace affresco::change {

/// A condition of one version of a program.
struct Side {
	const server::Condition* condition = nullptr; ///< It; nullptr always holds.
	/// Names a piece of code that isn't in the small form, by all it does (Reach::digest()): two pieces with one name
	/// give one answer for the same record and viewer.
	const std::function<std::string(const std::string& code)>* nameOf = nullptr;
};

/// What comparing found.
struct Compared {
	bool more = false;     ///< Something passes the new ones that no old one lets through.
	bool decided = true;   ///< Every case there can be was looked at; else `tried` of them, made from the seed.
	bool code = false;     ///< It depends on code that isn't the same in both, which was taken to answer anything.
	std::size_t tried = 0; ///< The cases looked at.
};

/// The most cases looked at before it samples instead.
inline constexpr std::size_t mostCases = 200000;
/// The cases a sample has.
inline constexpr std::size_t sampledCases = 20000;

/// Whether some record and viewer pass one of the new conditions and none of the old.
///
/// The values that conditions compare are drawn from a list that has, for each value, every constant it is compared
/// with, a value in each gap between them, nothing, true, false and a list: conditions made of comparisons can't tell
/// any other value from one of these. So looking at all of them decides it, for every record and every viewer there can
/// be.
/// @param before The old: one of them is enough. None: nothing passed.
/// @param after The new: one of them is enough.
/// @param seed Where a sample's cases come from.
/// @return What it found.
[[nodiscard]] Compared letsMore(const std::vector<Side>& before, const std::vector<Side>& after, std::uint64_t seed);

/// A condition written so that two are written alike only if they say the same. @param side It. @return It.
[[nodiscard]] std::string written(const Side& side);

} // namespace affresco::change
