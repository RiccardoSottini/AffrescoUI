#pragma once

/// @file
/// Who can read or do more after a change than before (RFC 0009 sections 10.1 and 10.5).

#include <affresco/core/Json.hpp>
#include <affresco/server/Program.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace affresco::change {

/// What a change does to who may read and do what.
struct Access {
	bool widened = false;          ///< Someone may do more than before, or it can't be said that nobody may.
	std::vector<std::string> more; ///< What is let through that wasn't, as sentences: "A guest may now read ...".
	std::vector<std::string> less; ///< What was, and isn't.
	/// `proven`: every record and viewer there can be was decided. `sampled`: `tried` cases, made from `seed`.
	/// `unknown`: something wasn't judged. A rule, a role or records that the change writes count as widened then; the
	/// new code of a command doesn't, as the rules still bound what it may read and write, and `says` names it.
	std::string verdict = "proven";
	std::string says;       ///< The verdict in a sentence, saying no more than was done.
	std::size_t tried = 0;  ///< The cases looked at.
	std::uint64_t seed = 0; ///< Sampled: where they came from.

	/// It as a review shows it. @return `{"widened", "more", "less", "verdict", "says", "tried", "seed"}`.
	[[nodiscard]] json toJson() const;
};

/// Compares who may do what in two versions of a program.
///
/// The rules of each role on each model are compared field by field; the rules that must hold, one by one. What decides
/// besides the rules is compared as it is written: how someone signs in, what makes a role, the checks before a call,
/// the routes anyone may call, who hears a topic, the work that runs as a role, the systems called, the limits, who may
/// ask in words. A rule or a role that reads a field whose records the change writes may let others through, and is
/// said to; so is every record a migration writes, and a field that isn't private any more.
/// @param before The program that runs. @param after The program proposed.
/// @param seed Where the cases of a sample come from.
/// @return What differs.
[[nodiscard]] Access compareAccess(const server::Program& before, const server::Program& after, std::uint64_t seed = 7);

} // namespace affresco::change
