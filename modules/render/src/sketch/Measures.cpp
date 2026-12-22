/// @file
/// simplify() and the measures of a stroke (Measures.hpp): points, lengths, ends, hull and rectangle.

#include "sketch/Measures.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>
#include <utility>
#include <vector>

namespace affresco {

namespace {

/// How many point visits simplify() may make, per point, before it keeps every point still undecided: a line shaped
/// so that each split peels off one point would otherwise cost the square of its points.
constexpr std::size_t simplifyVisitsPerPoint = 32;

} // namespace

std::vector<Vec2> simplify(std::span<const Vec2> points, float tolerance) {
	if(points.size() < 3) return {points.begin(), points.end()};
	const double allowed = tolerance > 0.0f && std::isfinite(tolerance) ? static_cast<double>(tolerance) : 0.0;
	std::vector<char> kept(points.size(), 0);
	kept.front() = 1;
	kept.back() = 1;
	// Ramer–Douglas–Peucker with a stack of spans instead of recursion, so no line is too long for it
	std::vector<std::pair<std::size_t, std::size_t>> spans{{0, points.size() - 1}};
	std::size_t visits = 0;
	const std::size_t budget = simplifyVisitsPerPoint * points.size();
	while(!spans.empty()) {
		const auto [first, last] = spans.back();
		spans.pop_back();
		if(last - first < 2) continue;
		if(visits > budget) { // past the budget: keep the rest, which strays from nothing
			std::fill(kept.begin() + static_cast<std::ptrdiff_t>(first),
			          kept.begin() + static_cast<std::ptrdiff_t>(last), char{1});
			continue;
		}
		visits += last - first - 1;
		std::size_t farthest = first;
		double farthestDistance = allowed;
		for(std::size_t i = first + 1; i < last; ++i) {
			const double away = sketch::distanceToSegment(points[i], points[first], points[last]);
			if(away > farthestDistance) {
				farthestDistance = away;
				farthest = i;
			}
		}
		if(farthest == first) continue; // every point within the tolerance
		kept[farthest] = 1;
		spans.emplace_back(farthest, last);
		spans.emplace_back(first, farthest);
	}
	std::vector<Vec2> result;
	for(std::size_t i = 0; i < points.size(); ++i)
		if(kept[i] != 0) result.push_back(points[i]);
	return result;
}

namespace sketch {

std::vector<Vec2> finitePoints(std::span<const Vec2> points) {
	std::vector<Vec2> result;
	result.reserve(std::min(points.size(), maxStrokePoints));
	for(const Vec2 point : points) {
		if(result.size() == maxStrokePoints) break;
		if(!std::isfinite(point.x) || !std::isfinite(point.y)) continue;
		const Vec2 clamped{std::clamp(point.x, -sketchMagnitude, sketchMagnitude),
		                   std::clamp(point.y, -sketchMagnitude, sketchMagnitude)};
		if(!result.empty() && result.back() == clamped) continue;
		result.push_back(clamped);
	}
	return result;
}

double distance(Vec2 first, Vec2 second) noexcept {
	const double x = static_cast<double>(second.x) - first.x;
	const double y = static_cast<double>(second.y) - first.y;
	return std::sqrt(x * x + y * y);
}

double distanceToSegment(Vec2 point, Vec2 start, Vec2 end) noexcept {
	const double segmentX = static_cast<double>(end.x) - start.x;
	const double segmentY = static_cast<double>(end.y) - start.y;
	const double pointX = static_cast<double>(point.x) - start.x;
	const double pointY = static_cast<double>(point.y) - start.y;
	const double squared = segmentX * segmentX + segmentY * segmentY;
	const double along = squared > 0.0 ? std::clamp((pointX * segmentX + pointY * segmentY) / squared, 0.0, 1.0) : 0.0;
	const double x = pointX - along * segmentX;
	const double y = pointY - along * segmentY;
	return std::sqrt(x * x + y * y);
}

Direction directionOf(Vec2 from, Vec2 to) noexcept {
	const double length = distance(from, to);
	if(!(length > 0.0)) return {};
	return {(static_cast<double>(to.x) - from.x) / length, (static_cast<double>(to.y) - from.y) / length};
}

double pathLength(std::span<const Vec2> points) noexcept {
	double length = 0.0;
	for(std::size_t i = 1; i < points.size(); ++i) length += distance(points[i - 1], points[i]);
	return length;
}

Rect boundsOf(std::span<const Vec2> points) noexcept {
	if(points.empty()) return {};
	Rect bounds{points.front().x, points.front().y, points.front().x, points.front().y};
	for(const Vec2 point : points) {
		bounds.left = std::min(bounds.left, point.x);
		bounds.top = std::min(bounds.top, point.y);
		bounds.right = std::max(bounds.right, point.x);
		bounds.bottom = std::max(bounds.bottom, point.y);
	}
	return bounds;
}

double diagonalOf(const Rect& bounds) noexcept {
	return distance({bounds.left, bounds.top}, {bounds.right, bounds.bottom});
}

Rect unite(const Rect& first, const Rect& second) noexcept {
	return {std::min(first.left, second.left), std::min(first.top, second.top), std::max(first.right, second.right),
	        std::max(first.bottom, second.bottom)};
}

double gapBetween(const Rect& first, const Rect& second) noexcept {
	const double x =
	    std::max({0.0, static_cast<double>(second.left) - first.right, static_cast<double>(first.left) - second.right});
	const double y =
	    std::max({0.0, static_cast<double>(second.top) - first.bottom, static_cast<double>(first.top) - second.bottom});
	return std::sqrt(x * x + y * y);
}

namespace {

/// A point part of the way along a segment.
/// @param start The segment's start.
/// @param end Its end.
/// @param share How far along, 0 to 1.
/// @return The point.
Vec2 partway(Vec2 start, Vec2 end, double share) noexcept {
	return {static_cast<float>(start.x + share * (static_cast<double>(end.x) - start.x)),
	        static_cast<float>(start.y + share * (static_cast<double>(end.y) - start.y))};
}

} // namespace

Loop closingLoop(std::span<const Vec2> points) noexcept {
	const std::size_t last = points.size() - 1;
	Loop loop{0, last, distance(points.front(), points.back())};
	const double half = pathLength(points) / 2.0;
	// Each half against the other's end, every segment cut at the half way: a tail drawn past the start ends the
	// loop where the line comes back to it, and a lead-in before the loop starts it where the line first passes the end
	double walked = 0.0;
	for(std::size_t i = 1; i <= last; ++i) {
		const double segment = distance(points[i - 1], points[i]);
		const double before = walked;
		walked += segment;
		if(!(segment > 0.0)) continue;
		if(walked > half) { // reaches into the second half: against the start
			const Vec2 from =
			    before < half ? partway(points[i - 1], points[i], (half - before) / segment) : points[i - 1];
			const double gap = distanceToSegment(points.front(), from, points[i]);
			if(gap < loop.gap) loop = {0, i, gap};
		}
		if(before < half) { // reaches into the first half: against the end
			const Vec2 to = walked > half ? partway(points[i - 1], points[i], (half - before) / segment) : points[i];
			const double gap = distanceToSegment(points.back(), points[i - 1], to);
			if(gap < loop.gap) loop = {i - 1, last, gap};
		}
	}
	return loop;
}

std::vector<Vec2> convexHull(std::span<const Vec2> points) {
	std::vector<Vec2> sorted(points.begin(), points.end());
	std::ranges::sort(sorted, [](Vec2 a, Vec2 b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
	const auto repeated = std::ranges::unique(sorted);
	sorted.erase(repeated.begin(), repeated.end());
	if(sorted.size() < 3) return sorted;
	// The turn from a to b to c: positive when counterclockwise in a y-up frame
	const auto turn = [](Vec2 a, Vec2 b, Vec2 c) {
		return (static_cast<double>(b.x) - a.x) * (static_cast<double>(c.y) - a.y) -
		       (static_cast<double>(b.y) - a.y) * (static_cast<double>(c.x) - a.x);
	};
	std::vector<Vec2> hull(2 * sorted.size());
	std::size_t size = 0;
	for(const Vec2 point : sorted) { // the lower chain
		while(size >= 2 && turn(hull[size - 2], hull[size - 1], point) <= 0.0) --size;
		hull[size++] = point;
	}
	const std::size_t lower = size + 1;
	for(std::size_t i = sorted.size() - 1; i-- > 0;) { // the upper chain
		while(size >= lower && turn(hull[size - 2], hull[size - 1], sorted[i]) <= 0.0) --size;
		hull[size++] = sorted[i];
	}
	hull.resize(size - 1); // the last is the first again
	return hull;
}

double depthInside(std::span<const Vec2> hull, Vec2 point) noexcept {
	if(hull.size() < 3) return 0.0;
	double depth = std::numeric_limits<double>::infinity();
	for(std::size_t i = 0; i < hull.size(); ++i) {
		const Vec2 a = hull[i];
		const Vec2 b = hull[(i + 1) % hull.size()];
		const double side = distance(a, b);
		if(!(side > 0.0)) continue;
		// Counterclockwise: the inside is to the left of each side, where the turn is positive
		const double left = ((static_cast<double>(b.x) - a.x) * (static_cast<double>(point.y) - a.y) -
		                     (static_cast<double>(b.y) - a.y) * (static_cast<double>(point.x) - a.x)) /
		                    side;
		if(!(left > 0.0)) return 0.0;
		depth = std::min(depth, left);
	}
	return std::isfinite(depth) ? depth : 0.0;
}

double polygonArea(std::span<const Vec2> polygon) noexcept {
	double twice = 0.0;
	for(std::size_t i = 0; i < polygon.size(); ++i) {
		const Vec2 a = polygon[i];
		const Vec2 b = polygon[(i + 1) % polygon.size()];
		twice += static_cast<double>(a.x) * b.y - static_cast<double>(b.x) * a.y;
	}
	return std::abs(twice) / 2.0;
}

namespace {

/// The rectangle around points with a side along a direction.
/// @param points The points, at least one.
/// @param axis The side's unit direction.
/// @return The rectangle.
OrientedRect rectangleAlong(std::span<const Vec2> points, Direction axis) noexcept {
	OrientedRect rectangle{axis, 0.0, 0.0, 0.0, 0.0};
	for(std::size_t i = 0; i < points.size(); ++i) {
		const double along = points[i].x * axis.x + points[i].y * axis.y;
		const double across = points[i].y * axis.x - points[i].x * axis.y;
		if(i == 0 || along < rectangle.minimumAlong) rectangle.minimumAlong = along;
		if(i == 0 || along > rectangle.maximumAlong) rectangle.maximumAlong = along;
		if(i == 0 || across < rectangle.minimumAcross) rectangle.minimumAcross = across;
		if(i == 0 || across > rectangle.maximumAcross) rectangle.maximumAcross = across;
	}
	return rectangle;
}

} // namespace

OrientedRect smallestRectangle(std::span<const Vec2> hull) {
	if(hull.empty()) return {};
	if(hull.size() < 2) return rectangleAlong(hull, {1.0, 0.0});
	// The edges by length, longest first, the earlier first among equals: a total order, so every platform tries the
	// same ones
	std::vector<std::pair<double, std::size_t>> edges;
	edges.reserve(hull.size());
	for(std::size_t i = 0; i < hull.size(); ++i) edges.emplace_back(distance(hull[i], hull[(i + 1) % hull.size()]), i);
	std::ranges::sort(edges, [](const auto& a, const auto& b) {
		return a.first > b.first || (a.first == b.first && a.second < b.second);
	});
	edges.resize(std::min(edges.size(), rectangleSidesTried));
	OrientedRect best = rectangleAlong(hull, {1.0, 0.0});
	for(const auto& [length, index] : edges) {
		if(!(length > 0.0)) continue;
		const OrientedRect candidate = rectangleAlong(hull, directionOf(hull[index], hull[(index + 1) % hull.size()]));
		if(candidate.area() < best.area()) best = candidate;
	}
	return best;
}

std::size_t cornersReached(std::span<const Vec2> points, const OrientedRect& rectangle, double reach) noexcept {
	const std::array<std::pair<double, double>, 4> corners{{{rectangle.minimumAlong, rectangle.minimumAcross},
	                                                        {rectangle.maximumAlong, rectangle.minimumAcross},
	                                                        {rectangle.maximumAlong, rectangle.maximumAcross},
	                                                        {rectangle.minimumAlong, rectangle.maximumAcross}}};
	std::array<bool, 4> reached{};
	for(const Vec2 point : points) {
		const double along = point.x * rectangle.axis.x + point.y * rectangle.axis.y;
		const double across = point.y * rectangle.axis.x - point.x * rectangle.axis.y;
		for(std::size_t i = 0; i < corners.size(); ++i) {
			const double x = along - corners[i].first;
			const double y = across - corners[i].second;
			if(x * x + y * y <= reach * reach) reached[i] = true;
		}
	}
	return static_cast<std::size_t>(std::ranges::count(reached, true));
}

} // namespace sketch

} // namespace affresco
