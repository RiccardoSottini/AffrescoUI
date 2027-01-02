/// @file
/// Expression functions of animation: the row of keyframeValue, a timeline track's value at a time. It eases as
/// TimelineView draws, so the interface gives its work (InterfaceParts.hpp).

#include "ExpressionFunctions.hpp"

#include <array>

namespace affresco::format::detail {
namespace {

/// The table.
constexpr auto table = std::to_array<Function>({
    {.name = "keyframeValue",
	 .arguments = "track, time",
	 .about = "A timeline track's value at a time (seconds), eased between its keyframes { time, value, easing } "
	          "(step, linear, bezier or [x1, y1, x2, y2]); null without keyframes",
	 .fewest = 2,
	 .most = 2},
});

} // namespace

std::span<const Function> keyframeFunctions() { return table; }

} // namespace affresco::format::detail
