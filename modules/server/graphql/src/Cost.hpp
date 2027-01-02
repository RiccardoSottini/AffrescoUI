#pragma once

/// @file
/// What an operation costs before it is looked at: its fields with its fragments put in, without putting them in.

#include "affresco/graphql/Document.hpp"
#include "affresco/graphql/Error.hpp"

#include <cstddef>
#include <exception>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace affresco::graphql {

/// Counts a document's operations. A fragment is counted once and added wherever it is spread, so a document made to
/// grow costs no more than its length.
class Counter {
public:
	/// Starts. @param document The document, which outlives this.
	explicit Counter(const Document& document) : document_(document) {}
	/// Counts an operation, or a fragment nobody spreads.
	/// @param selections What it takes.
	/// @return Why it can't be answered: it is past a limit, or a fragment spreads itself. Nothing if it can.
	[[nodiscard]] std::optional<Error> check(const std::vector<Selection>& selections);

private:
	/// What a selection comes to.
	struct Cost {
		std::size_t fields = 0;  ///< Its fields.
		std::size_t aliases = 0; ///< Of them, those with a name of their own.
		std::size_t levels = 0;  ///< Selections inside one another, fragments too.
	};
	/// Thrown when it can't be answered.
	struct Stop : std::exception {
		/// One. @param why Why.
		explicit Stop(Error why) : error(std::move(why)) {}
		Error error; ///< Why.
	};

	/// Counts a selection. @param selections It. @param level How far in it is. @return Its cost.
	Cost cost(const std::vector<Selection>& selections, std::size_t level);
	/// Counts one part. @param selection It. @param level How far in it is. @return Its cost.
	Cost cost(const Selection& selection, std::size_t level);
	/// Counts a fragment, once. @param selection The spread. @param level How far in it is. @return Its cost.
	Cost fragment(const Selection& selection, std::size_t level);

	const Document& document_;                         ///< The document.
	std::map<std::string, std::optional<Cost>> known_; ///< Fragments counted; nothing for one that is being counted.
};

} // namespace affresco::graphql
