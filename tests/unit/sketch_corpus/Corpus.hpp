#pragma once

/// @file
/// The recogniser's corpus: strokes drawn by a generator with fixed seeds, the way a hand draws each family of mark.
/// Each sample is one mark's strokes (a box, an ellipse, an arrow, a line, a cross, a tick, or ink), at a scale of 20
/// to 600 window units, turned up to 20° (lines and arrows any way), with a hand's jitter and wobble, its points as far
/// apart as a pointer's moves, and hurried variants: an open circle, a box with a tail, a stroke drawn on past its
/// start.
///
/// The test (sketch_recognise.cpp) and the benchmark (tests/perf/sketch.cpp) read it. Everything is derived from the
/// seed with a counter-based generator (splitmix64), so the corpus is the same on every run; the trigonometry is the
/// platform's, so a point may differ in its last bit between platforms, which is why the test measures shares.

#include <affresco/render/Sketch.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <numbers>
#include <string>
#include <vector>

namespace affresco::sketch::corpus {

/// The families of marks, as the test's confusion table lists them.
enum class Family : std::uint8_t { Box, Ellipse, Arrow, Cross, Line, Tick, Ink };

/// The families, in order.
inline constexpr std::array families = {Family::Box,  Family::Ellipse, Family::Arrow, Family::Cross,
                                        Family::Line, Family::Tick,    Family::Ink};

/// A family's name.
/// @param family The family.
/// @return E.g. "box".
inline const char* nameOf(Family family) {
	constexpr std::array names = {"box", "ellipse", "arrow", "cross", "line", "tick", "ink"};
	return names[static_cast<std::size_t>(family)];
}

/// One mark as drawn.
struct Sample {
	Family family = Family::Ink;   ///< What it is.
	std::string variant{};         ///< How it was drawn, e.g. "box with a tail".
	std::vector<Stroke> strokes{}; ///< Its strokes, in the order drawn.
};

/// A deterministic generator: splitmix64.
class Random {
public:
	/// Starts from a seed.
	/// @param seed The seed.
	explicit Random(std::uint64_t seed) : state_(seed) {}

	/// The next number, uniform in [low, high).
	/// @param low The least.
	/// @param high The bound.
	/// @return The number.
	double uniform(double low, double high) {
		state_ += 0x9e3779b97f4a7c15ull;
		std::uint64_t mixed = state_;
		mixed = (mixed ^ (mixed >> 30)) * 0xbf58476d1ce4e5b9ull;
		mixed = (mixed ^ (mixed >> 27)) * 0x94d049bb133111ebull;
		mixed ^= mixed >> 31;
		return low + (high - low) * static_cast<double>(mixed >> 11) * 0x1.0p-53;
	}
	/// Whether a coin lands heads, with a chance.
	/// @param chance The chance, 0 to 1.
	/// @return Whether.
	bool chance(double chance) { return uniform(0.0, 1.0) < chance; }
	/// A whole number in [low, high].
	/// @param low The least.
	/// @param high The most.
	/// @return The number.
	int between(int low, int high) { return low + static_cast<int>(uniform(0.0, static_cast<double>(high - low + 1))); }

private:
	std::uint64_t state_; ///< The counter.
};

/// A point in the generator's double precision.
struct Point {
	double x = 0.0; ///< Horizontal.
	double y = 0.0; ///< Vertical (down on screen).
};

/// A line as a hand would draw it: the ideal line sampled at a pointer's spacing, wobbled and jittered, turned and
/// placed, with no two points nearer than strokePointSpacing (as the window keeps them).
struct Hand {
	double spacing = 4.0;   ///< How far apart the pointer's moves are.
	double wobble = 0.01;   ///< A slow wobble's size, as a share of the scale.
	double jitter = 0.5;    ///< A point's jitter, in window units.
	double angle = 0.0;     ///< The turn, in radians.
	Point centre{500, 400}; ///< Where the shape's origin goes.
	double scale = 100.0;   ///< The shape's size, for the wobble.
};

/// Draws an ideal line by hand.
/// @param random The generator.
/// @param hand How.
/// @param ideal The ideal line, densely sampled (around the origin).
/// @return The stroke.
inline Stroke draw(Random& random, const Hand& hand, const std::vector<Point>& ideal) {
	std::vector<Point> spaced;
	double since = hand.spacing;
	for(std::size_t i = 0; i < ideal.size(); ++i) {
		if(i > 0) since += std::hypot(ideal[i].x - ideal[i - 1].x, ideal[i].y - ideal[i - 1].y);
		if(since >= hand.spacing || i + 1 == ideal.size()) {
			spaced.push_back(ideal[i]);
			since = 0.0;
		}
	}
	const double amplitude = hand.wobble * hand.scale;
	const double phaseX = random.uniform(0.0, 6.283);
	const double phaseY = random.uniform(0.0, 6.283);
	const double waves = random.uniform(1.0, 3.0);
	const double cosine = std::cos(hand.angle);
	const double sine = std::sin(hand.angle);
	Stroke stroke;
	for(std::size_t i = 0; i < spaced.size(); ++i) {
		const double along = spaced.size() > 1 ? static_cast<double>(i) / static_cast<double>(spaced.size() - 1) : 0.0;
		const double x = spaced[i].x + amplitude * std::sin(waves * 6.283 * along + phaseX) +
		                 random.uniform(-hand.jitter, hand.jitter);
		const double y = spaced[i].y + amplitude * std::sin(waves * 5.1 * along + phaseY) +
		                 random.uniform(-hand.jitter, hand.jitter);
		const Vec2 point{static_cast<float>(hand.centre.x + x * cosine - y * sine),
		                 static_cast<float>(hand.centre.y + x * sine + y * cosine)};
		if(!stroke.points.empty()) {
			const Vec2 last = stroke.points.back();
			if(std::hypot(point.x - last.x, point.y - last.y) < strokePointSpacing) continue;
		}
		stroke.points.push_back(point);
	}
	return stroke;
}

/// Samples a polyline densely (every unit).
/// @param corners Its corners.
/// @return The points.
inline std::vector<Point> polyline(const std::vector<Point>& corners) {
	std::vector<Point> points;
	for(std::size_t i = 1; i < corners.size(); ++i) {
		const Point a = corners[i - 1];
		const Point b = corners[i];
		const auto steps = static_cast<std::size_t>(std::max(1.0, std::ceil(std::hypot(b.x - a.x, b.y - a.y))));
		for(std::size_t step = 0; step < steps; ++step) {
			const double t = static_cast<double>(step) / static_cast<double>(steps);
			points.push_back({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t});
		}
	}
	if(!corners.empty()) points.push_back(corners.back());
	return points;
}

/// Samples a parametric curve densely.
/// @param from The parameter's start.
/// @param to Its end.
/// @param length About how long the curve is, for the number of samples.
/// @param at The curve.
/// @return The points.
inline std::vector<Point> curve(double from, double to, double length, const std::function<Point(double)>& at) {
	const auto steps = static_cast<std::size_t>(std::max(8.0, std::ceil(length)));
	std::vector<Point> points;
	for(std::size_t step = 0; step <= steps; ++step)
		points.push_back(at(from + (to - from) * static_cast<double>(step) / static_cast<double>(steps)));
	return points;
}

/// A hand for a mark: its scale, spacing, wobble and turn.
/// @param random The generator.
/// @param scale The mark's size.
/// @param turn The most it is turned, in degrees.
/// @return The hand.
inline Hand handFor(Random& random, double scale, double turn) {
	Hand hand;
	hand.scale = scale;
	hand.spacing = random.uniform(2.0, std::max(3.0, std::min(12.0, scale / 12.0)));
	hand.wobble = random.uniform(0.0, 0.012);
	hand.jitter = random.uniform(0.2, 0.9);
	hand.angle = random.uniform(-turn, turn) * std::numbers::pi / 180.0;
	hand.centre = {random.uniform(100.0, 1100.0), random.uniform(100.0, 800.0)};
	return hand;
}

/// The family's scale: 20 to 600 units, smaller ones as likely as larger ones (uniform in the logarithm).
/// @param random The generator.
/// @return The scale.
inline double scaleFor(Random& random) { return 20.0 * std::exp(random.uniform(0.0, std::log(30.0))); }

/// A box: a rectangle with slightly rounded corners, from a corner or a side, either way round, closed, open, or
/// drawn on past its start (a tail).
/// @param random The generator.
/// @return The sample.
inline Sample box(Random& random) {
	const double width = scaleFor(random);
	const double height = width * random.uniform(0.3, 1.0);
	const double radius = random.uniform(0.0, 0.12) * height;
	// The perimeter as a function of its share, from the top left corner, clockwise on screen
	const std::array sides = {width - 2 * radius, height - 2 * radius, width - 2 * radius, height - 2 * radius};
	const double arc = radius * std::numbers::pi / 2.0;
	const double perimeter = sides[0] + sides[1] + sides[2] + sides[3] + 4 * arc;
	const auto at = [&](double share) {
		double left = std::fmod(share + 4.0, 1.0) * perimeter;
		const std::array<Point, 4> starts = {
		    {{radius, 0}, {width, radius}, {width - radius, height}, {0, height - radius}}};
		const std::array<Point, 4> directions = {{{1, 0}, {0, 1}, {-1, 0}, {0, -1}}};
		for(std::size_t side = 0; side < 4; ++side) {
			if(left <= sides[side])
				return Point{starts[side].x + directions[side].x * left, starts[side].y + directions[side].y * left};
			left -= sides[side];
			const Point corner{starts[side].x + directions[side].x * sides[side],
			                   starts[side].y + directions[side].y * sides[side]};
			if(left <= arc) {
				const double turn = radius > 0 ? left / radius : 0.0;
				const Point next = directions[(side + 1) % 4];
				return Point{
				    corner.x + directions[side].x * radius * std::sin(turn) + next.x * radius * (1 - std::cos(turn)),
				    corner.y + directions[side].y * radius * std::sin(turn) + next.y * radius * (1 - std::cos(turn))};
			}
			left -= arc;
		}
		return Point{radius, 0};
	};
	Sample sample{Family::Box, "box", {}};
	double start = random.chance(0.6) ? random.uniform(-0.02, 0.02) : random.uniform(0.0, 1.0);
	double sweep = 1.0 + random.uniform(-0.02, 0.04);
	if(random.chance(0.25)) {
		sample.variant = "box left open";
		sweep = 1.0 - random.uniform(0.02, 0.05);
	} else if(random.chance(0.33)) {
		sample.variant = "box with a tail";
		sweep = 1.0 + random.uniform(0.08, 0.2);
	}
	const double direction = random.chance(0.75) ? 1.0 : -1.0;
	const Hand hand = handFor(random, std::max(width, height), 20.0);
	sample.strokes.push_back(draw(random, hand, curve(0.0, sweep, perimeter * sweep, [&](double t) {
		                              const Point point = at(start + direction * t);
		                              return Point{point.x - width / 2, point.y - height / 2};
	                              })));
	return sample;
}

/// An ellipse: closed, left open (a hurried circle), or drawn on past its start.
/// @param random The generator.
/// @return The sample.
inline Sample ellipse(Random& random) {
	const double width = scaleFor(random);
	const double height = width * random.uniform(0.35, 1.0);
	Sample sample{Family::Ellipse, "ellipse", {}};
	double sweep = 1.0 + random.uniform(-0.02, 0.04);
	if(random.chance(0.3)) {
		sample.variant = "circle left open";
		sweep = 1.0 - random.uniform(0.02, 0.07);
	} else if(random.chance(0.3)) {
		sample.variant = "ellipse drawn on";
		sweep = 1.0 + random.uniform(0.05, 0.15);
	}
	const double start = random.uniform(0.0, 2 * std::numbers::pi);
	const double direction = random.chance(0.6) ? 1.0 : -1.0;
	const double squash = random.uniform(-0.04, 0.04); // a hand's circle is a little egg-shaped
	const Hand hand = handFor(random, width, 20.0);
	const double length = std::numbers::pi * (width + height) / 2.0 * sweep;
	sample.strokes.push_back(draw(random, hand, curve(0.0, sweep * 2 * std::numbers::pi, length, [&](double t) {
		                              const double angle = start + direction * t;
		                              const double egg = 1.0 + squash * std::sin(angle);
		                              return Point{width / 2 * std::cos(angle) * egg, height / 2 * std::sin(angle)};
	                              })));
	return sample;
}

/// A line, straight or bowed a little, any way.
/// @param random The generator.
/// @return The sample.
inline Sample line(Random& random) {
	const double length = scaleFor(random);
	const double bow = random.uniform(-0.03, 0.03) * length;
	const Hand hand = handFor(random, length, 180.0);
	Sample sample{Family::Line, "line", {}};
	sample.strokes.push_back(draw(random, hand, curve(0.0, 1.0, length, [&](double t) {
		                              return Point{(t - 0.5) * length, bow * 4 * t * (1 - t)};
	                              })));
	return sample;
}

/// An arrow, any way: in one stroke with one barb or both, or a line then its head (a V, or two barbs).
/// @param random The generator.
/// @return The sample.
inline Sample arrow(Random& random) {
	const double length = scaleFor(random);
	const double barb = std::max(6.0, length * random.uniform(0.12, 0.3));
	const double spread = random.uniform(25.0, 40.0) * std::numbers::pi / 180.0;
	const double side = random.chance(0.5) ? 1.0 : -1.0;
	const Point tail{-length / 2, 0};
	const Point tip{length / 2, 0};
	const Point one{tip.x - barb * std::cos(spread), side * barb * std::sin(spread)};
	const Point other{tip.x - barb * std::cos(spread), -side * barb * std::sin(spread)};
	Hand hand = handFor(random, length, 180.0);
	Sample sample{Family::Arrow, {}, {}};
	const int kind = random.between(0, 3);
	if(kind == 0) {
		sample.variant = "arrow in one stroke, one barb";
		sample.strokes.push_back(draw(random, hand, polyline({tail, tip, one})));
	} else if(kind == 1) {
		sample.variant = "arrow in one stroke, both barbs";
		sample.strokes.push_back(draw(random, hand, polyline({tail, tip, one, tip, other})));
	} else if(kind == 2) {
		sample.variant = "line, then a V";
		sample.strokes.push_back(draw(random, hand, polyline({tail, tip})));
		hand.scale = barb;
		sample.strokes.push_back(draw(random, hand, polyline({one, tip, other})));
	} else {
		sample.variant = "line, then two barbs";
		sample.strokes.push_back(draw(random, hand, polyline({tail, tip})));
		hand.scale = barb;
		sample.strokes.push_back(draw(random, hand, polyline({tip, one})));
		sample.strokes.push_back(draw(random, hand, polyline({tip, other})));
	}
	return sample;
}

/// A cross: two strokes meeting near their middles at 60° to 120°.
/// @param random The generator.
/// @return The sample.
inline Sample cross(Random& random) {
	const double length = scaleFor(random);
	const double between = random.uniform(60.0, 120.0) * std::numbers::pi / 180.0;
	const Hand hand = handFor(random, length, 20.0);
	Sample sample{Family::Cross, "cross", {}};
	for(int stroke = 0; stroke < 2; ++stroke) {
		const double angle = std::numbers::pi / 4 + (stroke == 0 ? 0.0 : between);
		const double size = length * random.uniform(0.75, 1.0);
		const double shift = random.uniform(-0.1, 0.1) * size;
		const double x = std::cos(angle);
		const double y = std::sin(angle);
		sample.strokes.push_back(draw(random, hand,
		                              polyline({{(shift - size / 2) * x, (shift - size / 2) * y},
		                                        {(shift + size / 2) * x, (shift + size / 2) * y}})));
	}
	return sample;
}

/// A tick: a short leg down, then one 1.6 to 3 times as long up, mostly to the right, mirrored now and then.
/// @param random The generator.
/// @return The sample.
inline Sample tick(Random& random) {
	const double size = scaleFor(random);
	const double down = size * random.uniform(0.3, 0.45);
	const double up = down * random.uniform(1.6, 3.0);
	const double fall = random.uniform(35.0, 65.0) * std::numbers::pi / 180.0;
	const double rise = random.uniform(45.0, 75.0) * std::numbers::pi / 180.0;
	const double across = random.chance(0.2) ? -1.0 : 1.0;
	const Hand hand = handFor(random, size, 10.0);
	const Point corner{across * down * std::cos(fall), down * std::sin(fall)};
	Sample sample{Family::Tick, across > 0 ? "tick" : "mirrored tick", {}};
	sample.strokes.push_back(draw(
	    random, hand,
	    polyline({{0.0, 0.0}, corner, {corner.x + across * up * std::cos(rise), corner.y - up * std::sin(rise)}})));
	return sample;
}

/// Ink: cursive loops, a word printed in strokes, a scribble, a wave or a spiral. Never read: each must stay ink.
/// @param random The generator.
/// @return The sample.
inline Sample ink(Random& random) {
	const double height = random.uniform(14.0, 60.0);
	Sample sample{Family::Ink, {}, {}};
	Hand hand = handFor(random, height, 10.0);
	hand.wobble = random.uniform(0.0, 0.03);
	switch(random.between(0, 4)) {
	case 0: { // cursive: a prolate cycloid's loops
		sample.variant = "cursive";
		const double loops = random.between(2, 6);
		const double step = height * random.uniform(0.35, 0.6);
		sample.strokes.push_back(draw(
		    random, hand, curve(0.0, loops * 2 * std::numbers::pi, loops * height * 3, [&](double t) {
			    return Point{step * t / std::numbers::pi - height * 0.35 * std::sin(t), -height * 0.5 * std::cos(t)};
		    })));
		break;
	}
	case 1: { // printed: a word of short strokes, its first a stem
		sample.variant = "printed word";
		double x = 0.0;
		const int letters = random.between(3, 6);
		for(int letter = 0; letter < letters; ++letter) {
			const double width = height * random.uniform(0.4, 0.7);
			const int shape = letter == 0 ? 0 : random.between(0, 3);
			std::vector<Point> ideal;
			if(shape == 0) ideal = polyline({{x, -height / 2}, {x, height / 2}}); // a stem
			else if(shape == 1)                                                   // an arch
				ideal = curve(0.0, std::numbers::pi, width * 2, [&](double t) {
					return Point{x + width / 2 - width / 2 * std::cos(t), height / 2 - height * std::sin(t)};
				});
			else if(shape == 2) // a "c"
				ideal = curve(0.8, 5.5, width * 3, [&](double t) {
					return Point{x + width / 2 + width / 2 * std::cos(t), height / 4 + height / 4 * std::sin(t)};
				});
			else // an "o"
				ideal = curve(0.0, 2 * std::numbers::pi, width * 3, [&](double t) {
					return Point{x + width / 2 + width / 2 * std::cos(t), height / 4 + height / 4 * std::sin(t)};
				});
			sample.strokes.push_back(draw(random, hand, ideal));
			x += (shape == 0 ? 0.0 : width) + height * random.uniform(0.15, 0.4);
		}
		break;
	}
	case 2: { // a scribble: back and forth
		sample.variant = "scribble";
		const double width = height * random.uniform(1.5, 4.0);
		std::vector<Point> corners;
		const int turns = random.between(5, 12);
		for(int turn = 0; turn <= turns; ++turn)
			corners.push_back(
			    {width * turn / turns, (turn % 2 == 0 ? -1.0 : 1.0) * height / 2 * random.uniform(0.7, 1.0)});
		sample.strokes.push_back(draw(random, hand, polyline(corners)));
		break;
	}
	case 3: { // a wave
		sample.variant = "wave";
		const double width = height * random.uniform(2.0, 4.0);
		const double waves = random.uniform(1.5, 3.0);
		sample.strokes.push_back(draw(random, hand, curve(0.0, 1.0, width * 2, [&](double t) {
			                              return Point{width * t,
										               height / 2 * std::sin(t * waves * 2 * std::numbers::pi)};
		                              })));
		break;
	}
	default: { // a spiral, out from its middle
		sample.variant = "spiral";
		const double turns = random.uniform(1.5, 3.0);
		sample.strokes.push_back(
		    draw(random, hand, curve(0.0, turns * 2 * std::numbers::pi, height * turns * 4, [&](double t) {
			         const double radius = height * t / (turns * 2 * std::numbers::pi);
			         return Point{radius * std::cos(t), radius * std::sin(t)};
		         })));
		break;
	}
	}
	return sample;
}

/// The corpus: as many samples of each family, in the families' order.
/// @param seed The seed.
/// @param each How many samples of each family.
/// @return The samples.
inline std::vector<Sample> generate(std::uint64_t seed, std::size_t each) {
	Random random(seed);
	std::vector<Sample> samples;
	for(const Family family : families)
		for(std::size_t i = 0; i < each; ++i) {
			switch(family) {
			case Family::Box:
				samples.push_back(box(random));
				break;
			case Family::Ellipse:
				samples.push_back(ellipse(random));
				break;
			case Family::Arrow:
				samples.push_back(arrow(random));
				break;
			case Family::Cross:
				samples.push_back(cross(random));
				break;
			case Family::Line:
				samples.push_back(line(random));
				break;
			case Family::Tick:
				samples.push_back(tick(random));
				break;
			case Family::Ink:
				samples.push_back(ink(random));
				break;
			}
		}
	return samples;
}

} // namespace affresco::sketch::corpus
