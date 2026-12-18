#pragma once

/// @file
/// What LensLayer reads a collection with, shared by its reading part (LensItems.cpp) and the one that gives panels
/// their item keys (LensLayer.cpp).

#include "CompiledCache.hpp"
#include "CompiledNode.hpp"
#include "Expression.hpp"

#include <optional>
#include <string>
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

/// The record a row shows: its item, when it is one (an object with a text "id"), else the first record its "with"
/// and "let" give.
/// @param row The row's variables, with its "with" and "let".
/// @param repeat Its repeat.
/// @return The record, owned by the scope, or nullptr.
[[nodiscard]] const json* recordIn(const Scope& row, const CompiledRepeat& repeat);

/// What identifies a row's item, the same way for the panels the app builds and the items a lens is given: its
/// record's id, else its item's "id" or "ref", else its key.
/// @param row The row's variables, with its "with" and "let".
/// @param repeat Its repeat.
/// @param key Its key (null for none).
/// @return The identity, or null when it has none.
[[nodiscard]] json identityIn(const Scope& row, const CompiledRepeat& repeat, const json& key);

} // namespace affresco::format
