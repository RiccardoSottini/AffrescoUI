#pragma once

/// @file
/// The edits a person's Sculpt gestures make (Screen::sculpt()): a part moved among its siblings, parts tucked into
/// their parent's "More" drawer or brought back. Each is planned against the document as version control keeps it,
/// written where the part is: compact operations on a JSON document's nodes, or a program's definition text, re-read
/// and checked before it is offered. A part neither notation writes literally (a repeat's item, a node a function or
/// a map builds) is a request for the assistant, never a guess. Pure: nothing here changes a document; the caller
/// submits the plan as one revision.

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

/// Plans moving a part to another place among its siblings.
/// @param documents The document.
/// @param address The part: "#id" or a JSON Pointer to a node.
/// @param toIndex Its place among its siblings, counted without it.
/// @return The plan: an RFC 6902 `move` within the same children, a program's sibling forms reordered, a request,
/// or a refusal.
[[nodiscard]] SculptPlan planMove(const SculptDocuments& documents, std::string_view address, std::size_t toIndex);

/// Plans tucking parts into their parent's "More" drawer, or bringing them back.
/// @param documents The document.
/// @param addresses The parts, at most maxSculptParts; a part named twice counts once.
/// @param tucked true to tuck them, false to bring them back.
/// @return The plan: `tucked` set or removed on each part that changes, a request, or a refusal.
[[nodiscard]] SculptPlan planTuck(const SculptDocuments& documents, std::span<const std::string> addresses,
                                  bool tucked);

} // namespace affresco::format
