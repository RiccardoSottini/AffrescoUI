#pragma once

/// @file
/// @brief What a format::Rules remembers of the documents it judged last (Rules.hpp, detail::RulesMemos). Every memo is
/// exact: a held copy, compared with `==` member by member and in order, never a hash, a size or a pointer; and it is
/// forgotten when the rules' inputs change (RulesMemos::invalidate()).

#include "affresco/format/Rules.hpp"

#include <affresco/core/Json.hpp>

#include <cstddef>
#include <cstdint>
#include <mutex>

namespace affresco::format {

/// @brief Tells whether two documents are equal but for their "state": the same other members in the same order, each
/// equal (`==`).
/// @param a A document.
/// @param b Another.
/// @return true if they are; false if either isn't an object.
[[nodiscard]] bool sameButState(const json& a, const json& b);

/// @brief A copy of a document without its "state".
/// @param document The document (an object).
/// @return The copy.
[[nodiscard]] json withoutState(const json& document);

namespace detail {

/// @brief The memos of one Rules. Its functions take the lock; none runs a judge while holding it.
struct RulesMemo {
	std::mutex mutex;             ///< Held while the memo is read or written.
	std::uint64_t generation = 0; ///< RulesMemos::generation() when what follows was learnt: stale if it differs.
	/// @brief The document the memos below are about, without its "state" (null for none): the one copy they share.
	json document;
	bool stateOnlyPasses = false;   ///< A full judge passed a change of `document`'s state only (judgeChange()).
	bool stateOnlyControls = false; ///< That judge scanned the controls too (checkChange(), not checkOwnChange()).
	bool valid = false;             ///< Rules::validate() passed `document` with `validState` as its "state".
	bool validHasState = false;     ///< That document had a "state".
	json validState;                ///< Its "state" (null if it had none).

	/// @brief Whether a full judge passed a change of the state only of the document @p after is but for its state,
	/// scanning the controls if @p scanControls: every judge but the state's then passes such a change again.
	/// @param after The document after a change.
	/// @param scanControls Whether the change is judged scanning the controls.
	/// @param now The rules' memo generation now.
	/// @return true if one did.
	[[nodiscard]] bool knowsStateOnlyPasses(const json& after, bool scanControls, std::uint64_t now);

	/// @brief Remembers that a full judge passed a change of the state only of @p after.
	/// @param after The document after the change.
	/// @param scanControls Whether the judge scanned the controls.
	/// @param now The rules' memo generation now.
	void rememberStateOnlyPasses(const json& after, bool scanControls, std::uint64_t now);

	/// @brief Whether Rules::validate() passed this very document.
	/// @param candidate The document.
	/// @param now The rules' memo generation now.
	/// @return true if it did.
	[[nodiscard]] bool knowsValid(const json& candidate, std::uint64_t now);

	/// @brief Remembers that Rules::validate() passed a document, if the memo is about it (a state-only change of it
	/// was judged): the copy is only taken once, for documents whose state changes alone.
	/// @param candidate The document.
	/// @param now The rules' memo generation now.
	void rememberValid(const json& candidate, std::uint64_t now);

	/// @brief About how many bytes of JSON the memo holds (approximateBytes()), for the measures of its cost.
	/// @return The bytes.
	[[nodiscard]] std::size_t heldBytes();

private:
	/// @brief Makes the memo about a document, forgetting what it knew of another, or of the same before the rules'
	/// inputs changed. The lock is held.
	/// @param about The document (its state is left out).
	/// @param now The rules' memo generation now.
	void holdLocked(const json& about, std::uint64_t now);
};

} // namespace detail

} // namespace affresco::format
