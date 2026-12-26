#pragma once

/// @file
/// The edits a person's Sculpt gestures make (Screen::sculpt()): a part moved among its siblings or into another node,
/// placed at a spot, resized or removed, parts tucked into their parent's "More" drawer or brought back. Each is
/// planned against the document as version control keeps it, written where the part is: compact operations on a JSON
/// document's nodes, or a program's definition text, re-read and checked before it is offered. A part neither notation
/// writes literally (a repeat's item, a node a function or a map builds) is a request for the assistant, never a guess.
/// Pure: nothing here changes a document; the caller submits the plan as one revision.

#include "affresco/core/Json.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::format {

/// What a planned gesture comes to (SculptPlan::step).
enum class SculptStep : std::uint8_t {
	Edit,   ///< A revision: SculptPlan::patch, described by SculptPlan::text.
	Refuse, ///< Nothing to do: SculptPlan::text says why.
	Ask     ///< The source can't take it as a plain edit: SculptPlan::text is the request for the assistant.
};

/// What a gesture becomes in the document.
struct SculptPlan {
	SculptStep step = SculptStep::Refuse; ///< What it comes to.
	json patch = json::array();           ///< Edit: RFC 6902 operations on the document as version control keeps it.
	/// Edit: what it did, for the revision's message after "Sculpt: " or "Style: " ("moved save to place 1").
	/// Refuse: why, a sentence for the person. Ask: the gesture in a sentence, for the assistant.
	std::string text{};
	std::vector<std::string> parts{}; ///< Ask: the addresses of the parts it is about, as the gesture gave them.
};

/// The two forms of one document a gesture is planned against.
struct SculptDocuments {
	const json* built = nullptr;  ///< As built, with no lens (VersionControl::document()): where parts are found.
	const json* source = nullptr; ///< As versioned (VersionControl::sourceDocument()): what the plan's patch edits.
};

/// The most parts one gesture may name: the eraser crosses a screen, not a document.
constexpr std::size_t maxSculptParts = 256;
/// The longest address a gesture may give, in bytes (as Runtime::source() takes).
constexpr std::size_t maxSculptAddress = 512;

/// A part's box in its parent, in pixels, for a placement or a resize (planPlace(), planResize()).
struct SculptBox {
	double left = 0.0;         ///< Its left edge, from its parent's left.
	double top = 0.0;          ///< Its top edge, from its parent's top.
	double width = 0.0;        ///< Its width.
	double height = 0.0;       ///< Its height.
	double parentWidth = 0.0;  ///< Its parent's width: a percentage and a right anchor are of it.
	double parentHeight = 0.0; ///< Its parent's height: a percentage and a bottom anchor are of it.
};

/// What Sculpt may do to a part beyond moving it among its siblings, for the window's handles (sculptReach()).
struct SculptReach {
	std::string name{};  ///< What a message calls it: its id, else its type; empty when there is no such node.
	std::string kind{};  ///< Its type ("row", "column", "panel"); empty when there is no such node.
	bool holds = false;  ///< It lays out children written in the document (no repeat makes them): a move goes in.
	bool width = false;  ///< Its width is the document's to write: a length in pixels or a percentage.
	bool height = false; ///< Its height is, so.
	bool placed = false; ///< Its parent places it by its own offsets (`x`, `y`, `anchors`): it goes to any spot.
};

/// Plans moving a part to another place among its siblings, or into another node.
/// @param documents The document.
/// @param address The part: "#id" or a JSON Pointer to a node.
/// @param toIndex Its place among its siblings, counted without it; or among the children of @p into.
/// @param into The node it goes into, "#id" or a JSON Pointer; empty, or its own parent, for its siblings.
/// @return The plan: an RFC 6902 `move` (the node keeps its id), a program's forms reordered or cut from one
/// definition's text and written into another's, a request, or a refusal.
[[nodiscard]] SculptPlan planMove(const SculptDocuments& documents, std::string_view address, std::size_t toIndex,
                                  std::string_view into = {});

/// Plans removing parts. Refused for the top part, and for a part another node or a handler still names (`#id` in an
/// anchor, an action's target or a `scrollTo`; `nodes.id` in a binding).
/// @param documents The document.
/// @param addresses The parts, at most maxSculptParts; a part named twice, or inside another, counts once.
/// @return The plan: an RFC 6902 `remove` of each, the forms deleted from a program's text, a request, or a refusal.
[[nodiscard]] SculptPlan planRemove(const SculptDocuments& documents, std::span<const std::string> addresses);

/// Plans resizing a part: its `width` or `height` written in the unit it is written in (pixels, or a percentage of
/// its parent's), rounded to a whole pixel or a tenth of a percent.
/// @param documents The document.
/// @param address The part.
/// @param box Its new size, and its parent's.
/// @param width Whether its width changes.
/// @param height Whether its height changes.
/// @return The plan, a request, or a refusal when the size isn't the document's to write (sculptReach()).
[[nodiscard]] SculptPlan planResize(const SculptDocuments& documents, std::string_view address, const SculptBox& box,
                                    bool width, bool height);

/// Plans placing a part at a spot of a parent that places its children by their offsets: on each axis the offsets it
/// already uses are written (`anchors` edges, else `x` and `y`), in their unit, as whole pixels.
/// @param documents The document.
/// @param address The part.
/// @param box Its new box, and its parent's size.
/// @return The plan, a request, or a refusal.
[[nodiscard]] SculptPlan planPlace(const SculptDocuments& documents, std::string_view address, const SculptBox& box);

/// What Sculpt may do to a part beyond moving it.
/// @param built The document as built.
/// @param address The part.
/// @return Its reach; nothing for an address that names no node.
[[nodiscard]] SculptReach sculptReach(const json& built, std::string_view address);

/// Plans tucking parts into their parent's "More" drawer, or bringing them back.
/// @param documents The document.
/// @param addresses The parts, at most maxSculptParts; a part named twice counts once.
/// @param tucked true to tuck them, false to bring them back.
/// @return The plan: `tucked` set or removed on each part that changes, a request, or a refusal.
[[nodiscard]] SculptPlan planTuck(const SculptDocuments& documents, std::span<const std::string> addresses,
                                  bool tucked);

} // namespace affresco::format
