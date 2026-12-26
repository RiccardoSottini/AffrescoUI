#pragma once

/// @file
/// The lens layer's nodes (LensLayer.hpp): where a collection is written, the node that replaces it while a lens shows
/// it, and the names only the layer may write. Plain JSON: nothing here evaluates or builds.

#include <affresco/core/Json.hpp>
#include <affresco/format/Shapes.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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

/// The fewest siblings of one kind (writtenKind()) that make a collection written out item by item.
inline constexpr std::size_t fewestWritten = 3;

/// What tells a node written out as one of a collection's items from another kind of node: the component it uses,
/// else its type, its keys (but its id, note, `when` and children) and, the same way, its children's.
/// @param node The node, as written.
/// @return The kind, or empty for a node that is none (it repeats, is a slot, holds its own items (isListed()) or
/// isn't an object).
[[nodiscard]] std::string writtenKind(const json& node);

/// Whether a node is a `list`, `table` or `tree` that holds its items itself (`items`) and repeats nothing: a
/// collection of its own, whose items a lens reads from that value, never writes.
/// @param node The node, as written.
/// @return true if it is.
[[nodiscard]] bool isListed(const json& node);

/// A run of siblings of one kind: a collection written out item by item.
struct WrittenRun {
	std::size_t first = 0; ///< Its first node's index in the children.
	std::size_t count = 0; ///< How many nodes it has: fewestWritten or more.
};

/// The runs of siblings of one kind (writtenKind()) a children list holds, fewestWritten nodes or more, each as long
/// as it goes.
/// @param children The children, as written.
/// @return The runs, in order.
[[nodiscard]] std::vector<WrittenRun> writtenRuns(const json& children);

/// How many nodes the collection written out at an address has: the run of siblings its node starts (writtenRuns()).
/// @param document The document.
/// @param address A JSON Pointer to a node in a children list.
/// @return The run's length, or 0 if no run starts there.
[[nodiscard]] std::size_t writtenCount(const json& document, std::string_view address);

/// Whether a lens may replace the run of siblings of one kind (writtenRuns()) known to start at an address:
/// lensTarget() for it, without reading the list's runs again.
/// @param document The document.
/// @param address A JSON Pointer to the run's first node.
/// @return false if the address is no node of the root, a screen or an overlay, or one inside another repeat's rows.
[[nodiscard]] bool takesLens(const json& document, std::string_view address);

/// The node a lens may replace: the object written at an address, when it repeats, holds its own items (isListed())
/// or starts a run of siblings of one kind (writtenRuns()), and no node around it repeats.
/// @param document The document.
/// @param address A JSON Pointer.
/// @return The node, or nullptr if the address is no such node of the root, a screen or an overlay, or one inside
/// another repeat's rows (shown once per row: a lens shows the outer one, grouped).
[[nodiscard]] json* lensTarget(json& document, std::string_view address);
/// The node a lens may replace, read only: the object written at an address, when it repeats, holds its own items
/// or starts a run of siblings of one kind, and no node around it repeats.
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

/// The most rows of a collection drawn into images for a lens (rowViews()): each one costs a picture. A lens that maps
/// a picture to rowViewField (Shapes.hpp) is given `{"source": <image>}` there for each of them.
inline constexpr std::size_t mostRowViews = 60;
/// The name of the image the row at an index of a collection is drawn into for a lens.
/// @param address The collection's address.
/// @param index The row's index in its repeat.
/// @return `lens-row-<hash of the address>-<index>`.
[[nodiscard]] std::string rowViewImage(std::string_view address, std::size_t index);
/// The app's own rows of a collection, each drawn into an image (rowViewImage()) and never on screen: its node as
/// written, repeating over its first mostRowViews items, with a `snapshot` and without the ids of its nodes (so the
/// window holds no part twice). A lens that maps a picture to rowViewField is given them as its children.
/// @param node The collection's node (lensTarget()).
/// @param address Its address.
/// @return The node, or null if its repeat isn't written so it can be capped.
[[nodiscard]] json rowViews(const json& node, std::string_view address);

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
/// Only a collection with an id is found (a run of siblings by its first node's): without one, another list in its old
/// place can't be told from it.
/// @param document The document.
/// @param identity Its identity (collectionIdentity()).
/// @return Its address, or empty if it has no id or no node a lens may replace (lensTarget()) has it.
[[nodiscard]] std::string findCollection(const json& document, const json& identity);

/// The node that takes a collection's place: the lens's use, with the node's id and where it is placed. What the node
/// did for each item (its repeat, variables, condition, sizes, children) is the lens's to show. Unless the node said
/// how much room it takes, the lens takes the room the items left: it grows in a row or a column (unless the node
/// grows: its anchors and fill only place it across there), takes every column and the whole height of a grid, else it
/// fills. For a collection written out node by node (writtenRuns()), the node is its first: the lens keeps its id and
/// slot, not the room one of its items takes, and takes the room they all left. A lens whose parent's `height` is
/// written under 120 pixels is told so (`short`): it leaves its header out.
/// @param node The node written at the address.
/// @param use lensUse().
/// @param parent The node that holds it (its type, and a grid's `columns`), or null for none.
/// @param run Whether the node is the first of a run written out, not a repeat.
/// @return The node.
[[nodiscard]] json lensReplacement(const json& node, const json& use, const json& parent, bool run);
/// The node that takes the place of one of a written run's nodes after its first, which the lens's use replaces: one
/// that builds nothing, so the nodes after the run keep their places.
/// @return It.
[[nodiscard]] json lensSkipped();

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
