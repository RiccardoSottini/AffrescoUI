#pragma once

/// @file
/// What LensLayer reads a collection with, shared by its reading part (LensItems.cpp) and the one that gives panels
/// their item keys (LensLayer.cpp).

#include "CompiledCache.hpp"
#include "CompiledNode.hpp"
#include "Expression.hpp"
#include "Record.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::format {

/// The repeat inside a collection's rows whose items a lens shows, when the collection groups them ("columns" of
/// "cards").
struct InnerRepeat {
	/// A node between a row of the collection and the inner repeat.
	struct Between {
		CompiledRef node{};     ///< It, compiled.
		std::string relative{}; ///< Its place, after its outer row's: ".children[0]".
	};
	std::vector<Between> chain{}; ///< The nodes from the outer row's down to the repeat's parent.
	CompiledRef node{};           ///< The repeat's node.
	std::string relative{};       ///< Its place, after its outer row's.
};

/// The first repeat inside a collection's node, breadth first in document order, a few nodes deep at most.
/// @param compiler The compiler.
/// @param node The collection's node.
/// @return It, or std::nullopt if the collection's items hold none.
[[nodiscard]] std::optional<InnerRepeat> innerRepeat(const CompiledCache& compiler, const CompiledNode& node);

/// The time of day of a moment (milliseconds since 1970), in milliseconds from midnight: 0 for a value that is no
/// moment, or one too far from 1970 to be one (a stored 1e300), which no whole number of milliseconds holds.
/// @param moment The value.
/// @return The time of day, in [0, 86400000).
[[nodiscard]] std::int64_t timeOfDay(const json& moment);

/// Tells whether a panel's record is the root of the lens the layer shows a collection with: its node carries the
/// collection's address (lensOfKey) and is built where the layer put it, at the collection's own place. A node a
/// document writes with that mark elsewhere is no lens's root.
/// @param record The record.
/// @param address The collection's address.
/// @return Whether it is.
[[nodiscard]] bool isLensRootOf(const Record& record, std::string_view address);

/// Tells whether a call of `lensItems` is the one the layer wrote: in its lens root's own "with", under "items" for
/// the items, "group" for their grouping (lensUse()).
/// @param where The call's place ("root.children[0].with.items.$lensItems").
/// @param address The collection it asks for.
/// @param part What it asks for: "" for the items, "group" for their grouping.
/// @return Whether it is.
[[nodiscard]] bool isLensCallAt(std::string_view where, std::string_view address, std::string_view part);

/// What identifies a row's item, the same way for the panels the app builds and the items a lens is given: the item's
/// own "id", else its "ref" (a text or a whole number), else its key. What the row's "with" and "let" hold never
/// counts: an object they hold (the person a task belongs to) is the row's, not its item.
/// @param row The row's variables, with its "with" and "let".
/// @param repeat Its repeat.
/// @param key Its key (null for none).
/// @return The identity, or null when it has none.
[[nodiscard]] json identityIn(const Scope& row, const CompiledRepeat& repeat, const json& key);

/// An identity as the store keys records: a text, or a whole number's digits.
/// @param identity The identity.
/// @return The id, or std::nullopt for any other value.
[[nodiscard]] std::optional<std::string> recordIdOf(const json& identity);

} // namespace affresco::format
