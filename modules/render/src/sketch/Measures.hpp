#pragma once

/// @file
/// The measures recognise() reads of a stroke: its finite points, its length, bounds and diagonal, how near its ends
/// come (closed or not), how straight it is, its convex hull and the smallest rectangle around that, and which of
/// the rectangle's corners it reaches. Private to the recogniser and its tests.
///
/// Every measure is computed in double, point by point in the stroke's order, with no reduction whose order could
/// change, so the same stroke measures the same on every platform and no measure overflows for points within
/// sketchMagnitude.

#include "affresco/render/Sketch.hpp"

#include <cstddef>
#include <span>
#include <vector>

namespace affresco::sketch {

/// The largest coordinate a stroke keeps, either sign (VectorPath's default limit): farther points are clamped to it,
/// so that ink always parses and no measure overflows.
inline constexpr float sketchMagnitude = 1.0e6f;

/// A direction or an offset in double precision.
struct Direction {
	double x = 0.0; ///< Horizontal.
	double y = 0.0; ///< Vertical.
};

/// A stroke's points as recognise() reads them: the finite ones, clamped to sketchMagnitude, at most maxStrokePoints,
/// no two in a row equal.
/// @param points The points as drawn (any values: NaN and infinities are dropped).
/// @return The points kept, in order.
[[nodiscard]] std::vector<Vec2> finitePoints(std::span<const Vec2> points);

/// The distance between two points.
/// @param first One point.
/// @param second The other.
/// @return The distance.
[[nodiscard]] double distance(Vec2 first, Vec2 second) noexcept;

/// The distance from a point to a segment.
/// @param point The point.
/// @param start The segment's start.
/// @param end The segment's end (the same as @p start for a point).
/// @return The distance to the segment's nearest point.
[[nodiscard]] double distanceToSegment(Vec2 point, Vec2 start, Vec2 end) noexcept;

/// The unit direction from one point to another.
/// @param from Where it starts.
/// @param to Where it goes.
/// @return The unit direction; (0, 0) when the points are equal.
[[nodiscard]] Direction directionOf(Vec2 from, Vec2 to) noexcept;

/// The length of a line through points, the sum of its segments in order.
/// @param points The points.
/// @return The length; 0 for fewer than two.
[[nodiscard]] double pathLength(std::span<const Vec2> points) noexcept;

/// The smallest box that holds points.
/// @param points The points.
/// @return The box; an empty one at (0, 0) for none.
[[nodiscard]] Rect boundsOf(std::span<const Vec2> points) noexcept;

/// The length of a box's diagonal: a stroke's size.
/// @param bounds The box.
/// @return The diagonal.
[[nodiscard]] double diagonalOf(const Rect& bounds) noexcept;

/// The smallest box that holds two boxes.
/// @param first One box.
/// @param second The other.
/// @return Their union.
[[nodiscard]] Rect unite(const Rect& first, const Rect& second) noexcept;

/// The gap between two boxes: 0 when they touch or overlap, else the distance between their nearest edges.
/// @param first One box.
/// @param second The other.
/// @return The gap.
[[nodiscard]] double gapBetween(const Rect& first, const Rect& second) noexcept;

/// The part of a stroke that closes on itself: where the line comes back nearest to one of its ends, from the other
/// half of the line. A tail drawn past the start (a box drawn round and on) or a lead-in before it is left out.
struct Loop {
	std::size_t first = 0; ///< The index of its first point.
	std::size_t last = 0;  ///< The index of its last point.
	double gap = 0.0;      ///< How far apart its ends are: 0 when the line crosses back over its start.
};

/// Finds where a stroke closes: the nearest the line's second half comes to its start, or its first half to its end.
/// Linear in the points.
/// @param points The points, at least one.
/// @return The loop; for an open stroke, its whole line, with a gap as large as its ends are apart.
[[nodiscard]] Loop closingLoop(std::span<const Vec2> points) noexcept;

/// The convex hull of points (Andrew's monotone chain), counterclockwise in a y-up frame, without repeats.
/// @param points The points.
/// @return The hull's corners; fewer than three for points on one line.
[[nodiscard]] std::vector<Vec2> convexHull(std::span<const Vec2> points);

/// How deep a point is inside a convex polygon: its distance to the nearest side, or 0 outside or on it.
/// @param hull The polygon, as convexHull() gives it (at least three corners).
/// @param point The point.
/// @return The depth.
[[nodiscard]] double depthInside(std::span<const Vec2> hull, Vec2 point) noexcept;

/// The area a polygon encloses (the shoelace formula, in order).
/// @param polygon Its corners, in order.
/// @return The area, never negative.
[[nodiscard]] double polygonArea(std::span<const Vec2> polygon) noexcept;

/// A rectangle at any angle: one side's direction and the extents along and across it.
struct OrientedRect {
	Direction axis{1.0, 0.0};   ///< The unit direction of its first side.
	double minimumAlong = 0.0;  ///< The least projection of the points on the axis.
	double maximumAlong = 0.0;  ///< The greatest projection on the axis.
	double minimumAcross = 0.0; ///< The least projection on the axis turned a quarter.
	double maximumAcross = 0.0; ///< The greatest projection on the axis turned a quarter.

	/// Its extent along the axis.
	[[nodiscard]] double along() const noexcept { return maximumAlong - minimumAlong; }
	/// Its extent across the axis.
	[[nodiscard]] double across() const noexcept { return maximumAcross - minimumAcross; }
	/// Its area.
	[[nodiscard]] double area() const noexcept { return along() * across(); }
};

/// How many of a hull's edges smallestRectangle() tries as a side: the longest ones, so that its cost stays linear.
inline constexpr std::size_t rectangleSidesTried = 32;

/// The smallest rectangle around a convex hull, with a side along one of its longest edges (a hull's smallest
/// rectangle has a side along one of its edges; a drawn box's sides are its longest).
/// @param hull The hull's corners, in order.
/// @return The rectangle; axis-aligned for fewer than two corners.
[[nodiscard]] OrientedRect smallestRectangle(std::span<const Vec2> hull);

/// How many of a rectangle's four corners a line reaches: has a point within a distance of.
/// @param points The line's points.
/// @param rectangle The rectangle.
/// @param reach How near counts, in window units.
/// @return 0 to 4.
[[nodiscard]] std::size_t cornersReached(std::span<const Vec2> points, const OrientedRect& rectangle,
                                         double reach) noexcept;

} // namespace affresco::sketch
