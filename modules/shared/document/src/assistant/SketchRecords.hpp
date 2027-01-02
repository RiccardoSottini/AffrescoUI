#pragma once

/// @file
/// The records of drawings, as a request carries them and its answers are held against them.

#include "affresco/core/Json.hpp"

#include <functional>
#include <span>
#include <string>
#include <string_view>

namespace affresco::format {

/// A drawing's record as the state and a request get it: without its ink, which stays in the engine's table.
/// @param record A record describeSketch() made.
/// @return It without "ink".
[[nodiscard]] json withoutInk(json record);

/// Whether a record is a drawing's (`"kind": "sketch"`).
/// @param record A pick record.
/// @return Whether it is.
[[nodiscard]] bool isSketch(const json& record);

/// What the landed check reads of the built tree, about nodes with ids ("#archive").
struct BuiltTree {
	/// Whether a node is inside another (one of its ancestors); empty for never.
	std::function<bool(std::string_view node, std::string_view container)> inside{};
	/// The node that holds a node: its nearest ancestor with an id, what a proposal that removes or moves it
	/// touches (ProposalInfo::touches); empty, or "", for none.
	std::function<std::string(std::string_view node)> holder{};
};

/// Whether a proposal landed where the person drew (the landed check): its touches (ProposalInfo::touches) against
/// what the marks named, by node ("#sidebar") or by a program's definition (its source's address). A touch is inside
/// when it is a place's container or a node the container holds directly, or a part, a node inside one, or the node
/// that holds one (removing or moving a part touches its holder). Touches of the state are the app's data, never a
/// place, and count for neither. Information only: it grants and decides nothing.
/// @param record A drawing's record.
/// @param touches What the proposal changes.
/// @param tree What it reads of the built tree.
/// @return `{"inside": whether a touch is something the drawing named, "outside": how many touches are not}`.
[[nodiscard]] json landed(const json& record, std::span<const std::string> touches, const BuiltTree& tree);

} // namespace affresco::format
