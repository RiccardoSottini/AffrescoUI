#pragma once

/// @file
/// The edits a person's Sculpt and Wire gestures make (Screen::sculpt()): a part moved among its siblings, parts
/// tucked into their parent's "More" drawer or brought back, a text wired to a collection's filter. Each is planned
/// against the document as version control keeps it, written where the part is: compact operations on a JSON
/// document's nodes, or a program's definition text, re-read and checked before it is offered. A part neither
/// notation writes literally (a repeat's item, a node a function or a map builds) is a request for the assistant,
/// never a guess. Pure: nothing here changes a document; the caller submits the plan as one revision.

#include "affresco/core/Json.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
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
	/// Edit: what it did, for the revision's message after "Sculpt: " or "Pigments: " ("moved save to place 1").
	/// Refuse: why, a sentence for the person. Ask: the gesture in a sentence, for the assistant.
	std::string text{};
	std::vector<std::string> parts{}; ///< Ask: the addresses of the parts it is about, as the gesture gave them.
};

/// The two forms of one document a gesture is planned against.
struct SculptDocuments {
	const json* built = nullptr;     ///< As built, with no lens (VersionControl::document()): where parts are found.
	const json* source = nullptr;    ///< As versioned (VersionControl::sourceDocument()): what the plan's patch edits.
	const json* liveState = nullptr; ///< The live state (VersionControl::state()), whose names a wire leaves; or none.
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

/// Whether a wire may filter one part by another, as the person was offered it (Wires::offers()), asked again when
/// the gesture lands: a part named by its place may have changed since.
using WireOffered = std::function<bool(const json& from, const json& to)>;

/// Plans a wire from a text to a collection that narrows it (format::Wires' "filter"): what describeWire() says it
/// writes, the collection's `filter` bound to what the text writes, the text first bound to a new state value when it
/// writes none. The collection may be a repeat's node: its `filter` is a key of its own.
/// @param documents The document.
/// @param from The text's part.
/// @param to The collection's part.
/// @param offered Whether "filter" is offered from the one node to the other; empty refuses every wire.
/// @return The plan, a request, or a refusal.
[[nodiscard]] SculptPlan planFilterWire(const SculptDocuments& documents, std::string_view from, std::string_view to,
                                        const WireOffered& offered);

} // namespace affresco::format
