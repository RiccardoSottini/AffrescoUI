/// @file
/// recognise(), tidy(), inkPath() and simplify(): what strokes say, on the device. The seams only, for now: no
/// marks, no shapes, no ink.

#include "affresco/render/Sketch.hpp"

#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace affresco {

std::vector<Vec2> simplify(std::span<const Vec2> points, float /*tolerance*/) {
	return {points.begin(), points.end()}; // not built yet: every point kept
}

std::vector<Mark> recognise(std::span<const Stroke> /*strokes*/) {
	return {}; // not built yet: no marks
}

VectorPath tidy(const Mark& /*mark*/) {
	return {}; // not built yet: no shape
}

// NOLINTNEXTLINE(modernize-use-string-view): the path it makes once built is its own
std::string inkPath(std::span<const Stroke> /*strokes*/, std::size_t /*maxBytes*/) {
	return {}; // not built yet: no ink
}

} // namespace affresco
