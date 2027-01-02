#pragma once

/// @file
/// What a change of a server means to its clients: a role's contract before and after, compared (README.md, RFC 0009
/// section 4).

#include <affresco/contract/Contract.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::contract {

/// What a change does to a client that knows the contract before it. The worst is last.
enum class Change : std::uint8_t {
	Same,     ///< Nothing a client relies on, though a sentence may read differently.
	Additive, ///< More than before: no client can break.
	Bridged,  ///< Another shape, and a bridge answers the old one.
	Breaking  ///< Less than before, or more asked of a caller, with no bridge.
};

/// A kind of change as a review writes it. @param change It. @return `same`, `additive`, `bridged` or `breaking`.
[[nodiscard]] std::string_view nameOf(Change change) noexcept;

/// One thing that differs.
struct Difference {
	Change change = Change::Additive; ///< What it does to a client.
	std::string at;                   ///< Its place in the contract: `queries.menu.arguments.course`.
	std::string why;                  ///< The reason, in a sentence.
};

/// A shape that is still answered after a change, though the contract has another in its place.
struct Bridge {
	std::string at;  ///< The old place: `models.dishes.fields.price`.
	std::string how; ///< What answers it, in a sentence.
	std::string to{}; ///< What has its place now, by its name: `dishes` for a query that was `menu`; else "".
};

/// Two contracts, compared.
struct Comparison {
	Change change = Change::Same;        ///< The worst of the differences.
	std::vector<Difference> differences; ///< What differs, in the order of the contract.
};

/// Compares a role's contract before and after a change. What a caller is given may only grow; what is asked of it may
/// only shrink. What a rule's condition lets through isn't in a contract: only the rules' names are compared.
/// @param before The contract clients know.
/// @param after The new one.
/// @param bridges What still answers the old shapes.
/// @return What differs, and what that means.
[[nodiscard]] Comparison compare(const Contract& before, const Contract& after,
                                 const std::vector<Bridge>& bridges = {});

/// The bridges a server has: a query or a command that says its old name (`:was`), and what the models' migrations
/// make: a field whose every step from the old version to the new has an inverse
/// answers a client that knows the old one.
/// @param before The server before. @param after The server after.
/// @return They.
[[nodiscard]] std::vector<Bridge> bridgesOf(const server::Program& before, const server::Program& after);

} // namespace affresco::contract
