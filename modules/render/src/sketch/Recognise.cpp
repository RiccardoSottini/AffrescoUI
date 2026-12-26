/// @file
/// recognise(): what strokes say, on the device, by rules rather than templates (four shapes need none, and rules
/// can be tested exactly). Each stroke is simplified and measured (Measures.hpp), read alone, then grouped with the
/// strokes after it: a stroke that goes down, then up for longer, is a tick; two crossing strokes are a cross, a line
/// with a head drawn after it is an arrow, and small marks written together with ink, or three of them, are ink.
///
/// Every threshold is a share of the stroke's own size, so a mark reads the same at any scale, with an absolute floor
/// where a share would fall below the pointer's precision.

#include "affresco/render/Sketch.hpp"
#include "sketch/Measures.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>
#include <vector>

namespace affresco {

namespace {

using sketch::Direction;

/// A stroke whose bounds' diagonal is shorter is a dot or a tap: ink.
constexpr double minimumMarkSize = 8.0;
/// Closed: a stroke's ends come nearer than this share of its diagonal.
constexpr double closedGap = 0.2;
/// A closed shape is at least this share of its stroke's length (the rest a tail or a lead-in).
constexpr double regionShare = 0.7;
/// The rest of the stroke goes at most this share of the shape's shorter side inside it (a spiral goes deeper).
constexpr double regionInside = 0.15;
/// A region's shorter side is at least this share of its longer one (else a line drawn there and back).
constexpr double thinRegion = 0.06;
/// A box reaches its rectangle's corners within this share of its shorter side,
constexpr double cornerReach = 0.12;
/// or within this, in window units (a small box's corners are a few points).
constexpr double cornerFloor = 3.0;
/// The rectangle's corners a box reaches: 3 or 4 (one may be in its gap).
constexpr std::size_t boxCorners = 3;
/// A box fills at least this share of its rectangle (an ellipse about 0.79).
constexpr double boxFill = 0.8;
/// A line's ends are apart by at least this share of its length.
constexpr double lineStraightness = 0.9;
/// Each stroke of a cross is at least this straight.
constexpr double crossStraightness = 0.85;
/// A cross's strokes meet within their middles: at least this share from either end.
constexpr double crossMiddle = 0.2;
/// A cross's strokes meet at 45° to 135°: the cosine between them at most this (cos 45°).
constexpr double crossAngle = 0.7072;
/// A cross's longer stroke is at most this many times its shorter.
constexpr double crossLengths = 3.0;
/// An arrow drawn in one stroke is simplified within this share of its size first.
constexpr double arrowTolerance = 0.02;
/// An arrow's shaft: the longest start of its stroke at least this straight.
constexpr double shaftStraightness = 0.92;
/// A head turns back from its shaft: the cosine between them at most this (about 100°).
constexpr double turnBack = -0.17;
/// A head stays within this share of the shaft's length of its tip,
constexpr double headRadius = 0.4;
/// reaches at most this share past it,
constexpr double headAhead = 0.1;
/// reaches back along the shaft by at least this share,
constexpr double headBack = 0.08;
/// comes within this share of the tip,
constexpr double headTouch = 0.15;
/// reaches this share to a side (to both sides for a head drawn apart),
constexpr double headSide = 0.04;
/// and is at most this share long (both barbs in one stroke go out and back).
constexpr double headLongest = 1.5;
/// A head drawn with its shaft is at least this share of the shaft long,
constexpr double headShortest = 0.08;
/// and at least this, in window units.
constexpr double headFloor = 4.0;
/// Marks are written together when they are this near each other,
constexpr double inkNear = 16.0;
/// or this share of the taller one's height,
constexpr double inkSpacing = 0.6;
/// and each is no bigger than this,
constexpr double inkStroke = 40.0;
/// or this many times the other's height (an "l" beside an "o").
constexpr double inkSizes = 3.0;
/// This many marks written together are writing (ink), whatever each says alone.
constexpr std::size_t inkRun = 3;
/// Each leg of a tick is at least this straight.
constexpr double tickStraightness = 0.9;
/// A tick's second leg is at least this many times its first,
constexpr double tickLongest = 1.3;
/// and at most this many.
constexpr double tickShortest = 5.0;
/// A tick's first leg goes down: its direction at least this far down (y down, 1 straight down),
constexpr double tickDown = 0.3;
/// and its second up, at least this far.
constexpr double tickUp = 0.5;
/// A tick's legs go the same way across, or one nearly straight down: their across parts' product at least minus this.
constexpr double tickAcross = 0.04;
/// A tick's first leg is at least this share of its size long.
constexpr double tickFirst = 0.12;

/// One stroke, read alone.
struct Reading {
	MarkShape shape = MarkShape::Ink; ///< What it says alone: Box, Ellipse, Arrow, Line, Tick or Ink.
	bool empty = true;                ///< Without a finite point: in no mark.
	Rect whole{};                     ///< Its points' box.
	Rect bounds{};                    ///< Its mark's box: a region's loop, without a tail; else whole.
	Vec2 from{};                      ///< A line's or an arrow's start, a tick's corner; else the centre of bounds.
	Vec2 to{};                        ///< A line's end, an arrow's tip, a tick's top; else the centre of bounds.
	double size = 0.0;                ///< The diagonal of whole.
	double straightness = 0.0;        ///< How far apart its ends are, as a share of its length (1: straight).
	std::vector<Vec2> points{};       ///< Its finite points, simplified.
};

/// A box's centre.
/// @param bounds The box.
/// @return Its centre.
Vec2 centreOf(const Rect& bounds) noexcept {
	return {bounds.left + (bounds.right - bounds.left) / 2.0f, bounds.top + (bounds.bottom - bounds.top) / 2.0f};
}

/// The dot product of two directions.
/// @param first One.
/// @param second The other.
/// @return The product.
double dot(Direction first, Direction second) noexcept { return first.x * second.x + first.y * second.y; }

/// The cross product of two directions: positive when the second turns clockwise on screen (y down).
/// @param first One.
/// @param second The other.
/// @return The product.
double cross(Direction first, Direction second) noexcept { return first.x * second.y - first.y * second.x; }

/// The offset from one point to another.
/// @param from Where it starts.
/// @param to Where it ends.
/// @return The offset.
Direction offset(Vec2 from, Vec2 to) noexcept {
	return {static_cast<double>(to.x) - from.x, static_cast<double>(to.y) - from.y};
}

/// Reads a closed stroke as a region: a box when it reaches three or four corners of the smallest rectangle around
/// it and fills that rectangle (the corners near right angles), else an ellipse.
/// @param reading The stroke, measured; its shape, bounds and ends are set when it is one.
/// @return Whether it is a region.
bool readRegion(Reading& reading) {
	const sketch::Loop loop = sketch::closingLoop(reading.points);
	if(!(loop.gap < closedGap * reading.size)) return false;
	const std::span<const Vec2> drawn =
	    std::span<const Vec2>(reading.points).subspan(loop.first, loop.last - loop.first + 1);
	if(!(sketch::pathLength(drawn) >= regionShare * sketch::pathLength(reading.points))) return false; // a loop in ink
	const std::vector<Vec2> hull = sketch::convexHull(drawn);
	if(hull.size() < 3) return false;
	const sketch::OrientedRect rectangle = sketch::smallestRectangle(hull);
	const double shorter = std::min(rectangle.along(), rectangle.across());
	const double longer = std::max(rectangle.along(), rectangle.across());
	if(!(shorter >= std::max(minimumMarkSize / 2.0, thinRegion * longer))) return false; // a line drawn there and back
	const double reach = regionInside * shorter; // a tail stays out or on the shape; a spiral winds inside it
	const auto inside = [&](std::size_t i) { return sketch::depthInside(hull, reading.points[i]) > reach; };
	for(std::size_t i = 0; i < loop.first; ++i)
		if(inside(i)) return false;
	for(std::size_t i = loop.last + 1; i < reading.points.size(); ++i)
		if(inside(i)) return false;
	const double fill = sketch::polygonArea(hull) / rectangle.area();
	const bool box =
	    sketch::cornersReached(drawn, rectangle, std::max(cornerFloor, cornerReach * shorter)) >= boxCorners &&
	    fill >= boxFill;
	reading.shape = box ? MarkShape::Box : MarkShape::Ellipse;
	reading.bounds = sketch::boundsOf(drawn);
	reading.from = reading.to = centreOf(reading.bounds);
	return true;
}

/// What a stroke drawn as an arrow's head does near the tip of its shaft.
struct HeadReach {
	bool near = true;     ///< Whether it stays near the tip: within headRadius, at most headAhead past it.
	double back = 0.0;    ///< How far back along the shaft it reaches (negative: behind the tip).
	double left = 0.0;    ///< How far it reaches to one side of the shaft (negative or 0).
	double right = 0.0;   ///< How far to the other side (positive or 0).
	double nearest = 0.0; ///< How near it comes to the tip.
	double length = 0.0;  ///< Its length.
};

/// Measures a stroke against the tip of a shaft.
/// @param points The stroke's points.
/// @param tip The shaft's tip.
/// @param pointing The shaft's unit direction, towards the tip.
/// @param shaft The shaft's length.
/// @return What it reaches.
HeadReach reachOf(std::span<const Vec2> points, Vec2 tip, Direction pointing, double shaft) noexcept {
	HeadReach reach;
	reach.nearest = shaft;
	for(const Vec2 point : points) {
		const Direction away = offset(tip, point);
		const double along = dot(away, pointing);
		const double side = cross(pointing, away);
		const double apart = sketch::distance(tip, point);
		if(apart > headRadius * shaft || along > headAhead * shaft) reach.near = false;
		reach.back = std::min(reach.back, along);
		reach.left = std::min(reach.left, side);
		reach.right = std::max(reach.right, side);
		reach.nearest = std::min(reach.nearest, apart);
	}
	reach.length = sketch::pathLength(points);
	return reach;
}

/// Whether what strokes reach makes a head: near the tip, touching it, reaching back, short beside the shaft.
/// @param reach What they reach together.
/// @param shaft The shaft's length.
/// @param bothSides Whether it must reach both sides of the shaft (a head drawn apart from it), or one (a barb drawn
/// with it).
/// @return Whether it is a head.
bool isHead(const HeadReach& reach, double shaft, bool bothSides) noexcept {
	const double side = std::max(2.0, headSide * shaft);
	const bool sides = bothSides ? reach.right >= side && reach.left <= -side : reach.right - reach.left >= side;
	return reach.near && sides && reach.nearest <= headTouch * shaft && reach.back <= -headBack * shaft &&
	       reach.length <= headLongest * shaft;
}

/// Reads a stroke as an arrow drawn in one go: a straight shaft, then a turn sharply back at its end (one barb or
/// both).
/// @param reading The stroke, measured; its shape and ends are set when it is one.
/// @return Whether it is an arrow.
bool readArrow(Reading& reading) {
	const std::vector<Vec2> coarse = simplify(
	    reading.points, static_cast<float>(std::max<double>(strokeSimplifyTolerance, arrowTolerance * reading.size)));
	if(coarse.size() < 3) return false;
	// The shaft: the longest start of the line that stays straight
	std::size_t tip = 1;
	double walked = sketch::distance(coarse[0], coarse[1]);
	for(std::size_t i = 2; i < coarse.size(); ++i) {
		walked += sketch::distance(coarse[i - 1], coarse[i]);
		if(sketch::distance(coarse[0], coarse[i]) < shaftStraightness * walked) break;
		tip = i;
	}
	if(tip + 1 >= coarse.size()) return false; // straight to its end: no head
	const double shaft = sketch::distance(coarse[0], coarse[tip]);
	if(shaft < minimumMarkSize) return false;
	const Direction pointing = sketch::directionOf(coarse[0], coarse[tip]);
	if(dot(pointing, sketch::directionOf(coarse[tip], coarse[tip + 1])) > turnBack) return false;
	const HeadReach reach = reachOf(std::span<const Vec2>(coarse).subspan(tip), coarse[tip], pointing, shaft);
	if(!isHead(reach, shaft, false) || reach.length < std::max(headFloor, headShortest * shaft)) return false;
	reading.shape = MarkShape::Arrow;
	reading.from = coarse[0];
	reading.to = coarse[tip];
	return true;
}

/// How straight a part of a stroke is: how far apart its ends are, as a share of its length.
/// @param points The part.
/// @return The share; 0 for a part of no length.
double straightnessOf(std::span<const Vec2> points) noexcept {
	const double length = sketch::pathLength(points);
	return length > 0.0 ? sketch::distance(points.front(), points.back()) / length : 0.0;
}

/// Reads a stroke as a tick: two straight legs meeting at its farthest point from the line between its ends, the
/// first going down, the second up and longer, both the same way across.
/// @param reading The stroke, measured; its shape and ends (the corner, the top) are set when it is one.
/// @return Whether it is a tick.
bool readTick(Reading& reading) {
	const std::vector<Vec2>& points = reading.points;
	if(points.size() < 3) return false;
	std::size_t corner = 1;
	for(std::size_t i = 1; i + 1 < points.size(); ++i)
		if(sketch::distanceToSegment(points[i], points.front(), points.back()) >
		   sketch::distanceToSegment(points[corner], points.front(), points.back()))
			corner = i;
	const std::span<const Vec2> all(points);
	const std::span<const Vec2> first = all.first(corner + 1), second = all.subspan(corner);
	const double down = sketch::distance(points.front(), points[corner]);
	const double up = sketch::distance(points[corner], points.back());
	if(straightnessOf(first) < tickStraightness || straightnessOf(second) < tickStraightness) return false;
	if(down < std::max(minimumMarkSize / 2.0, tickFirst * reading.size) || up < tickLongest * down ||
	   up > tickShortest * down)
		return false;
	const Direction downward = sketch::directionOf(points.front(), points[corner]);
	const Direction upward = sketch::directionOf(points[corner], points.back());
	if(downward.y < tickDown || upward.y > -tickUp || downward.x * upward.x < -tickAcross) return false;
	reading.shape = MarkShape::Tick;
	reading.from = points[corner];
	reading.to = points.back();
	return true;
}

/// Reads one stroke alone: measured, then a region, an arrow, a line, a tick or ink.
/// @param stroke The stroke.
/// @return What it says.
Reading readStroke(const Stroke& stroke) {
	Reading reading;
	const std::vector<Vec2> finite = sketch::finitePoints(stroke.points);
	if(finite.empty()) return reading;
	reading.empty = false;
	reading.points = simplify(finite);
	reading.whole = reading.bounds = sketch::boundsOf(finite);
	reading.from = reading.to = centreOf(reading.whole);
	reading.size = sketch::diagonalOf(reading.whole);
	const double length = sketch::pathLength(reading.points);
	reading.straightness =
	    length > 0.0 ? sketch::distance(reading.points.front(), reading.points.back()) / length : 0.0;
	if(reading.size < minimumMarkSize || readArrow(reading) || readRegion(reading)) return reading;
	if(reading.straightness >= lineStraightness) {
		reading.shape = MarkShape::Line;
		reading.from = reading.points.front();
		reading.to = reading.points.back();
		return reading;
	}
	readTick(reading);
	return reading;
}

/// A new mark of strokes read together.
/// @param shape What they say.
/// @param bounds Their box.
/// @param from Where it starts (an arrow's or a line's).
/// @param to Where it ends.
/// @param first The first stroke's index.
/// @param count How many strokes, from the first.
/// @return The mark.
Mark markOf(MarkShape shape, const Rect& bounds, Vec2 from, Vec2 to, std::size_t first, std::size_t count) {
	Mark mark;
	mark.shape = shape;
	mark.bounds = bounds;
	mark.from = from;
	mark.to = to;
	for(std::size_t i = 0; i < count; ++i) mark.strokes.push_back(first + i);
	return mark;
}

/// Whether two strokes read alone make a cross: both straight, crossing within their middles at 45° to 135°, of
/// lengths alike.
/// @param first The first stroke.
/// @param second The stroke drawn next.
/// @return Whether they do.
bool crosses(const Reading& first, const Reading& second) noexcept {
	const auto straight = [](const Reading& reading) {
		return !reading.empty && reading.size >= minimumMarkSize && reading.straightness >= crossStraightness &&
		       reading.shape != MarkShape::Box && reading.shape != MarkShape::Ellipse;
	};
	if(!straight(first) || !straight(second)) return false;
	const Vec2 start = first.points.front();
	const Direction along = offset(start, first.points.back());
	const Direction other = offset(second.points.front(), second.points.back());
	const Direction between = offset(start, second.points.front());
	const double turn = cross(along, other);
	const double lengths = std::sqrt(dot(along, along) * dot(other, other));
	if(!(std::abs(turn) > 0.0) || !(lengths > 0.0)) return false;
	const double onFirst = cross(between, other) / turn;
	const double onSecond = cross(between, along) / turn;
	const double longer = std::max(dot(along, along), dot(other, other));
	const double shorter = std::min(dot(along, along), dot(other, other));
	return onFirst >= crossMiddle && onFirst <= 1.0 - crossMiddle && onSecond >= crossMiddle &&
	       onSecond <= 1.0 - crossMiddle && std::abs(dot(along, other)) <= crossAngle * lengths &&
	       longer <= crossLengths * crossLengths * shorter;
}

/// Whether strokes are an arrow's head drawn after its shaft, at its tip: one (a V) or two (a barb each), reaching
/// back on both sides.
/// @param heads The strokes.
/// @param tip The shaft's tip.
/// @param tail The shaft's other end.
/// @return Whether they are.
bool headAt(std::span<const Reading> heads, Vec2 tip, Vec2 tail) noexcept {
	const double shaft = sketch::distance(tail, tip);
	const Direction pointing = sketch::directionOf(tail, tip);
	HeadReach together;
	together.nearest = shaft;
	for(const Reading& head : heads) {
		if(head.empty || head.shape == MarkShape::Box || head.shape == MarkShape::Ellipse) return false;
		const HeadReach reach = reachOf(head.points, tip, pointing, shaft);
		if(!reach.near || reach.nearest > headTouch * shaft) return false; // each one starts at the tip
		together.back = std::min(together.back, reach.back);
		together.left = std::min(together.left, reach.left);
		together.right = std::max(together.right, reach.right);
		together.nearest = std::min(together.nearest, reach.nearest);
		together.length += reach.length;
	}
	return isHead(together, shaft, true);
}

/// Reads strokes from one as an arrow drawn in parts: a line, then its head at either end, a V or two barbs.
/// @param readings Every stroke, read alone.
/// @param index The first one, the shaft.
/// @param marks The marks so far; the arrow is added when there is one.
/// @return How many strokes it takes; 0 for none.
std::size_t arrowAt(std::span<const Reading> readings, std::size_t index, std::vector<Mark>& marks) {
	const Reading& shaft = readings[index];
	if(shaft.shape != MarkShape::Line) return 0;
	for(std::size_t count = std::min<std::size_t>(readings.size() - index - 1, 2); count > 0; --count) {
		const std::span<const Reading> heads = readings.subspan(index + 1, count);
		for(const bool atEnd : {true, false}) { // the end drawn last first: a head is usually drawn where the line ends
			const Vec2 tip = atEnd ? shaft.to : shaft.from;
			const Vec2 tail = atEnd ? shaft.from : shaft.to;
			if(!headAt(heads, tip, tail)) continue;
			Rect bounds = shaft.whole;
			for(const Reading& head : heads) bounds = sketch::unite(bounds, head.whole);
			marks.push_back(markOf(MarkShape::Arrow, bounds, tail, tip, index, count + 1));
			return count + 1;
		}
	}
	return 0;
}

/// Whether two marks are written together, as letters are: near each other, and each no bigger than writing beside
/// the other.
/// @param first The one drawn first.
/// @param second The bounds of the one after it.
/// @return Whether.
bool writtenTogether(const Mark& first, const Rect& second) noexcept {
	const double height = std::max(first.bounds.height(), second.height());
	// Ink grows along its line as it is written: its height is its size; any other mark's size is its diagonal
	const double size = first.shape == MarkShape::Ink ? first.bounds.height() : sketch::diagonalOf(first.bounds);
	return sketch::gapBetween(first.bounds, second) <= std::max(inkNear, inkSpacing * height) &&
	       size <= std::max(inkStroke, inkSizes * second.height()) &&
	       sketch::diagonalOf(second) <= std::max(inkStroke, inkSizes * first.bounds.height());
}

/// Makes the last marks one ink mark when they are written together and are writing: two or more of them with ink
/// among them, or at least inkRun of them. A "t", an "o" or an "l" alone may read as a shape; among letters they are
/// ink, never read.
/// @param marks The marks; the last is new.
/// @param run How many marks at the end are written together, the new one included; 1 after they become ink.
void writeInk(std::vector<Mark>& marks, std::size_t& run) {
	if(marks.size() >= 2 && writtenTogether(marks[marks.size() - 2], marks.back().bounds)) ++run;
	else run = 1;
	if(run < 2) return;
	const auto first = static_cast<std::ptrdiff_t>(marks.size() - run);
	const bool ink =
	    std::any_of(marks.begin() + first, marks.end(), [](const Mark& mark) { return mark.shape == MarkShape::Ink; });
	if(!ink && run < inkRun) return;
	Mark& written = marks[marks.size() - run];
	for(auto mark = marks.begin() + first + 1; mark != marks.end(); ++mark) {
		written.bounds = sketch::unite(written.bounds, mark->bounds);
		written.strokes.insert(written.strokes.end(), mark->strokes.begin(), mark->strokes.end());
	}
	written.shape = MarkShape::Ink;
	written.from = written.to = centreOf(written.bounds);
	marks.resize(marks.size() - run + 1);
	run = 1;
}

/// Starts a mark at a stroke: a cross with the next, an arrow with its head, or the stroke alone.
/// @param readings Every stroke, read alone.
/// @param index The stroke.
/// @param marks The marks so far; the new one is added.
/// @return How many strokes it takes.
std::size_t startMark(std::span<const Reading> readings, std::size_t index, std::vector<Mark>& marks) {
	const Reading& reading = readings[index];
	if(index + 1 < readings.size() && crosses(reading, readings[index + 1])) {
		const Rect bounds = sketch::unite(reading.whole, readings[index + 1].whole);
		marks.push_back(markOf(MarkShape::Cross, bounds, centreOf(bounds), centreOf(bounds), index, 2));
		return 2;
	}
	if(const std::size_t taken = arrowAt(readings, index, marks); taken > 0) return taken;
	marks.push_back(markOf(reading.shape, reading.bounds, reading.from, reading.to, index, 1));
	return 1;
}

} // namespace

std::vector<Mark> recognise(std::span<const Stroke> strokes) {
	const std::size_t count = std::min(strokes.size(), maxSketchStrokes);
	std::vector<Reading> readings;
	readings.reserve(count);
	for(std::size_t i = 0; i < count; ++i) readings.push_back(readStroke(strokes[i]));
	std::vector<Mark> marks;
	std::size_t run = 1;
	for(std::size_t i = 0; i < count;) {
		const Reading& reading = readings[i];
		if(reading.empty) {
			++i;
			continue;
		}
		if(!marks.empty() && marks.back().shape == MarkShape::Ink && writtenTogether(marks.back(), reading.whole)) {
			Mark& ink = marks.back(); // written with the ink before it, even past the cap of marks
			ink.bounds = sketch::unite(ink.bounds, reading.whole);
			ink.from = ink.to = centreOf(ink.bounds);
			ink.strokes.push_back(i++);
			continue;
		}
		if(marks.size() == maxSketchMarks) break; // the strokes left are in no mark
		i += startMark(readings, i, marks);
		writeInk(marks, run);
	}
	return marks;
}

} // namespace affresco
