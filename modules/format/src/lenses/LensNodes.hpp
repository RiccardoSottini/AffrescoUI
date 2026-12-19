#pragma once

/// @file
/// The lens layer's nodes (LensLayer.hpp): where a collection is written, the node that replaces it while a lens shows
/// it, and the names only the layer may write. Plain JSON: nothing here evaluates or builds.

#include <affresco/core/Json.hpp>

#include <optional>
#include <string>
#include <string_view>

namespace affresco::format {

/// The expression function that gives a lens its items: `lensItems('<address>')`, and `lensItems('<address>',
/// 'group')` for their grouping. Only the layer writes it: a document that does is refused (lensNameProblem()).
inline constexpr std::string_view lensItemsName = "lensItems";
/// The action a lens runs to change one field of one item (`onSet`). Only the layer writes it.
inline constexpr std::string_view lensSetName = "lensSet";
/// The key the node in a collection's place carries: the collection's address. Only the layer writes it.
inline constexpr std::string_view lensOfKey = "lensOf";
/// The key a lens's item root carries: the item's identity (`"lensItem": "{{it.__identity}}"`). Only the kit's lenses
/// write it: a document's own lens is told its items' identities by their `__identity`.
inline constexpr std::string_view lensItemKey = "lensItem";

/// The node a lens may replace: the object written at an address, when it repeats and no node around it does.
/// @param document The document.
/// @param address A JSON Pointer.
/// @return The node, or nullptr if the address is no such node of the root, a screen or an overlay, or one inside
/// another repeat's rows (shown once per row: a lens shows the outer one, grouped).
[[nodiscard]] json* lensTarget(json& document, std::string_view address);
/// The node a lens may replace, read only: the object written at an address, when it repeats and no node around it
/// does.
/// @param document The document.
/// @param address A JSON Pointer.
/// @return The node, or nullptr if the address is no such node of the root, a screen or an overlay, or one inside
/// another repeat's rows.
[[nodiscard]] const json* lensTarget(const json& document, std::string_view address);

/// The node a lens shows a collection with.
/// @param address The collection's address.
/// @param lens The lens component ("lens.board").
/// @param mapping Role to field, as the lens is given it.
/// @param dated Whether the lens takes a `today` param: it is then given the screen's `state.today`, the day a screen
/// that must render the same every day keeps there (a lens that has none falls back to the local date).
/// @return `{use, with: {items, map, group, onSet, today?}, lensOf}`, without the keys it takes from the node it
/// replaces; null for an address that is no node of the root, a screen or an overlay, which it never writes into the
/// expressions.
[[nodiscard]] json lensUse(std::string_view address, std::string_view lens, const json& mapping, bool dated);
/// A lens's use (lensUse()) for its collection found at another address: the same lens, mapping and today.
/// @param use The use.
/// @param address The collection's new address.
/// @return The use, reading the items there.
[[nodiscard]] json lensUseAt(const json& use, std::string_view address);

/// What tells a collection's node from another's when the document changes: its id (every node has one, D15), or
/// else its repeat as written.
/// @param node The node written at a lens's address (lensTarget()).
/// @return `{"id": ...}` or `{"repeat": ...}`.
[[nodiscard]] json collectionIdentity(const json& node);
/// Whether a node is the collection an identity tells (collectionIdentity()).
/// @param node The node at an address (lensTarget()), or nullptr for none.
/// @param identity The identity.
/// @return true if it is.
[[nodiscard]] bool isCollection(const json* node, const json& identity);
/// Where the collection with an id is now, after a revision moved it (a node inserted before it, a parent wrapped).
/// Only a collection with an id is found: without one, another list in its old place can't be told from it.
/// @param document The document.
/// @param identity Its identity (collectionIdentity()).
/// @return Its address, or empty if it has no id or no repeating node has it.
[[nodiscard]] std::string findCollection(const json& document, const json& identity);

/// The node that takes a collection's place: the lens's use, with the node's id and where it is placed. What the node
/// did for each item (its repeat, variables, condition, sizes, children) is the lens's to show. Unless the node said
/// how much room it takes, the lens takes the room the items left: it grows in a row or a column (unless the node
/// grows: its anchors and fill only place it across there), takes every column and the whole height of a grid, else it
/// fills.
/// @param node The node written at the address.
/// @param use lensUse().
/// @param parentType The type of the node that holds it.
/// @return The node.
[[nodiscard]] json lensReplacement(const json& node, const json& use, std::string_view parentType);

/// Where a node written at an address is built, as records name it: "/root/children/0" is "root.children[0]".
/// @param address A JSON Pointer.
/// @return The place.
[[nodiscard]] std::string lensBuiltPath(std::string_view address);

/// A name only the lens layer may write, found in a document.
struct LensNameProblem {
	std::string place{};   ///< Where, as load errors say it: "root.children[2].text".
	std::string problem{}; ///< What.
};

/// Finds the first place a document writes a name only the lens layer may: a component named like one of the kit's
/// lenses (`lens.table`), or `lensItems`, `lensSet`, `lensOf` or `lensItem` as a word in any text (an expression, a
/// program, an action's name) or as a key.
/// @param document The document, a feature or a revision's.
/// @return The problem, or std::nullopt if there is none.
[[nodiscard]] std::optional<LensNameProblem> lensNameProblem(const json& document);

} // namespace affresco::format
