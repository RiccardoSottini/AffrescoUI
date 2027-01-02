#pragma once

/// @file
/// Node ids: where a screen's nodes are, the ids they have, and readable ids for the nodes that have none.
///
/// Every node has a stable id (SCREEN_FORMAT.md, "Every type"), so that agents, edits, rules and diffs address it by
/// name ("#label-blocked/text") instead of by position ("/root/children/0/children/3/text"). Templates get theirs from
/// `affrescoui_convert ids`; a node a revision adds without one gets one in the commit (DocumentRules::nameNodes).

#include "affresco/core/Json.hpp"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format {

/// Where a document's node trees start: "root", each form's "node" ("forms"), each of "screens", "templates" and
/// "overlays", and each component's "node", in that order.
/// @param document The document.
/// @return Each tree's JSON Pointer and node (pointing into @p document).
[[nodiscard]] std::vector<std::pair<std::string, const json*>> nodeTrees(const json& document);

/// Finds the first node with an id, in forEachNode()'s order, and stops there: what "#id" paths refer to.
/// @param document The document.
/// @param id The id, without '#'.
/// @return The node's JSON Pointer, or std::nullopt.
[[nodiscard]] std::optional<std::string> findNodeWithId(const json& document, std::string_view id);

/// Calls a function for every node of a document, parents first, in document order: "root", then the forms'
/// "node"s, "screens", "templates", "overlays" and the components' "node"s. A component's `{"slot": true}` placeholder
/// is not a node.
/// @param document The document.
/// @param visit Gets each node and its JSON Pointer.
void forEachNode(const json& document, const std::function<void(const json& node, const std::string& pointer)>& visit);

/// An id that more than one node has.
struct DuplicateId {
	std::string id;                    ///< The id.
	std::vector<std::string> pointers; ///< The nodes that have it, as JSON Pointers, in document order.
};

/// The ids that more than one node of a document has. Ids are unique per form: a form stands in place of "root",
/// so an id may come once in "root" and once in each form ("forms"), and is the part's identity across them; within
/// one form, or between a form and the screens, templates, overlays and components, it may not.
/// @param document The document.
/// @return Each such id once per clash, in the order its second node comes; a clash within a form lists that form's
///         nodes and the others outside "root".
[[nodiscard]] std::vector<DuplicateId> duplicateIds(const json& document);

/// Every id the nodes of a document have, sorted, each once.
/// @param document The document.
/// @return The ids.
[[nodiscard]] std::vector<std::string> nodeIds(const json& document);

/// Writes a node's JSON Pointer the way errors and findings name places: "/root/children/2" is
/// "root.children[2]", "/components/chip/node" is "components.chip.node".
/// @param pointer The pointer.
/// @return The place.
[[nodiscard]] std::string placeOf(std::string_view pointer);

/// Tells whether a JSON Pointer is where a node goes: "/root", "/screens/<name>", "/templates/<name>",
/// "/components/<name>/node", "/forms/<name>/node", or one of their "children" ("/children/<index>" or "/children/-")
/// at any depth.
/// @param pointer The pointer.
/// @return true if a value there is a node.
[[nodiscard]] bool isNodePlace(std::string_view pointer);

/// Gives readable ids to nodes that have none, unique among the ids a document already has.
///
/// An id is the node's type, then up to three words from what it shows or does: its text, placeholder, bound path,
/// repeat variable, tooltip, style or click action ("label-blocked", "textarea-new-card", "row-card"), else its
/// parent's id ("panel-top-bar"). Words are lower-case ASCII joined by '-'; a taken id gets "-2", "-3", ... A "use"
/// is named after its component ("move-button-2"). Its id replaces the id of the component's node in what is built,
/// as every property of a use does: the component's own id addresses the component in edits.
class NodeNamer {
public:
	/// A namer for nodes going into a document.
	/// @param document The document, whose ids are taken.
	explicit NodeNamer(const json& document);

	/// Gets the JSON Pointer of each node named and the id it got.
	using Visit = std::function<void(const std::string& pointer, const std::string& id)>;

	/// Gives an id to a node and to each node inside it that has none.
	/// @param node The node, changed in place.
	/// @param pointer Where it is (or goes), for @p visit.
	/// @param parentId The id of the node it goes into, or "" (words for a node that shows nothing).
	/// @param visit Gets each node named (may be empty).
	void name(json& node, const std::string& pointer, std::string_view parentId, const Visit& visit = {});

	/// Gives ids to the nodes of a whole document that have none.
	/// @param document The document, changed in place.
	/// @return Each node named, as its JSON Pointer and the id it got, in document order.
	[[nodiscard]] static std::vector<std::pair<std::string, std::string>> nameAll(json& document);

private:
	/// The id a node gets, reserved so that no other node gets it.
	/// @param node The node.
	/// @param parentId Its parent's id, or "".
	/// @return The id.
	std::string newId(const json& node, std::string_view parentId);

	/// The type a node is built as, in words: its "type", else its style's (and so on), else "panel"; a "use"
	/// is its component's name.
	/// @param node The node.
	/// @return The words, joined by '-'.
	[[nodiscard]] std::string typeOf(const json& node) const;

	/// Tells whether an id is the document's or was given out.
	/// @param id The id.
	/// @return true if it is taken.
	[[nodiscard]] bool taken(const std::string& id) const;

	json styles_;                              ///< The document's "styles", which may give a node its type.
	std::vector<std::string> documentIds_;     ///< Every id in the document, sorted, each once.
	std::set<std::string, std::less<>> given_; ///< The ids given out.
	/// The number to try next after an id that was taken: every number below it is taken too, so a revision that
	/// adds many alike nodes doesn't try "-2", "-3", ... again for each of them.
	std::map<std::string, int, std::less<>> next_;
};

} // namespace affresco::format
