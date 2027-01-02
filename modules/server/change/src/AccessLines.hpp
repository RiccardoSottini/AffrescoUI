#pragma once

/// @file
/// The parts of comparing access that aren't rules (Access.hpp): signing in, roles, checks, routes and topics.

#include "Reach.hpp"

#include <affresco/server/Program.hpp>

#include <functional>
#include <string>
#include <vector>

namespace affresco::change {

/// Two versions of a program, with what their code reaches.
struct Versions {
	const server::Program& before; ///< The one that runs.
	const server::Program& after;  ///< The one proposed.
	const Reach& reachBefore;      ///< Of its code.
	const Reach& reachAfter;       ///< Of its code.

	/// Whether a definition is written the same in both, with everything its code reaches. @param name Its name.
	/// @return true if so.
	[[nodiscard]] bool same(const std::string& name) const {
		return reachBefore.digest(reachBefore.text(name)) == reachAfter.digest(reachAfter.text(name));
	}
};

/// Told of something let through that wasn't. @p proven is false when it can't be said that it lets more through.
using More = std::function<void(const std::string& line, bool proven)>;
/// Told of something that isn't let through any more.
using Less = std::function<void(const std::string& line)>;

/// Compares what decides besides the rules. @param versions The two. @param more Told what is more. @param less What is
/// less.
void compareDoors(const Versions& versions, const More& more, const Less& less);

/// Names as a sentence has them: `name, course and price`. @param names They. @return It.
[[nodiscard]] std::string listed(const std::vector<std::string>& names);
/// A word with its article: `a guest`, `an owner`. @param word It. @return Both.
[[nodiscard]] std::string withArticle(const std::string& word);

} // namespace affresco::change
