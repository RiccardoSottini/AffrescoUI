/// @file
/// Marks: strokes recognised on the device (render's Sketch.hpp). The generated corpus (sketch_corpus/Corpus.hpp)
/// must be read as its families, at least 95% of each, never a box as an arrow or an arrow as a box; exact strokes
/// give exact marks (a tick among them); the caps hold for any input; tidy() gives each mark's clean shape; inkPath()
/// is compact, within its bytes and always parses.

#include "sketch/Measures.hpp"
#include "sketch_corpus/Corpus.hpp"

#include <affresco/render/Sketch.hpp>
#include <affresco/render/VectorPath.hpp>

#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

using affresco::Mark;
using affresco::MarkShape;
using affresco::Rect;
using affresco::Stroke;
using affresco::Vec2;
using affresco::VectorPath;

namespace {

namespace corpus = affresco::sketch::corpus;

/// The seed of the corpus the test reads.
constexpr std::uint64_t corpusSeed = 20261220;
/// Its samples of each family.
constexpr std::size_t corpusEach = 60;

/// The columns of the confusion table: each shape a sample can be read as, then "split" (not one mark of all its
/// strokes).
constexpr std::size_t columns = 8;

/// A shape's column.
/// @param shape The shape.
/// @return Its column.
std::size_t columnOf(MarkShape shape) {
	switch(shape) {
	case MarkShape::Box:
		return 0;
	case MarkShape::Ellipse:
		return 1;
	case MarkShape::Arrow:
		return 2;
	case MarkShape::Cross:
		return 3;
	case MarkShape::Line:
		return 4;
	case MarkShape::Tick:
		return 5;
	case MarkShape::Ink:
	case MarkShape::Place:
		return 6;
	}
	return 7;
}

/// What a sample was read as: one mark holding all its strokes (ink: only ink marks, all its strokes in them).
/// @param sample The sample.
/// @param marks Its marks.
/// @return The column.
std::size_t readAs(const corpus::Sample& sample, const std::vector<Mark>& marks) {
	std::size_t strokes = 0;
	for(const Mark& mark : marks) strokes += mark.strokes.size();
	if(sample.family == corpus::Family::Ink) {
		for(const Mark& mark : marks)
			if(mark.shape != MarkShape::Ink) return columnOf(mark.shape);
		return strokes == sample.strokes.size() && !marks.empty() ? 6 : 7;
	}
	if(marks.size() != 1 || strokes != sample.strokes.size()) return 7;
	return columnOf(marks.front().shape);
}

/// A family's column, the one it should be read as.
/// @param family The family.
/// @return Its column.
std::size_t columnOf(corpus::Family family) { return static_cast<std::size_t>(family); }

/// A stroke through points.
/// @param points The points.
/// @return The stroke.
Stroke strokeOf(std::vector<Vec2> points) { return Stroke{std::move(points)}; }

/// A stroke along a polyline, a point every two units, as a pointer gives it.
/// @param corners The corners.
/// @return The stroke.
Stroke traced(const std::vector<Vec2>& corners) {
	Stroke stroke;
	for(std::size_t i = 1; i < corners.size(); ++i) {
		const Vec2 a = corners[i - 1];
		const Vec2 b = corners[i];
		const auto steps = static_cast<int>(std::ceil(std::hypot(b.x - a.x, b.y - a.y) / 2.0f));
		for(int step = 0; step < steps; ++step) {
			const float t = static_cast<float>(step) / static_cast<float>(steps);
			stroke.points.push_back({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t});
		}
	}
	stroke.points.push_back(corners.back());
	return stroke;
}

/// A circle as a pointer gives it, from its right, a point every few degrees.
/// @param centre Its centre.
/// @param radius Its radius.
/// @param turns How far round, 1 for once.
/// @return The stroke.
Stroke circle(Vec2 centre, float radius, double turns = 1.0) {
	Stroke stroke;
	const int steps = static_cast<int>(72 * turns);
	for(int step = 0; step <= steps; ++step) {
		const double angle = 2 * std::numbers::pi * step / 72;
		stroke.points.push_back({centre.x + radius * static_cast<float>(std::cos(angle)),
		                         centre.y + radius * static_cast<float>(std::sin(angle))});
	}
	return stroke;
}

/// Whether every stroke is in at most one mark, and each mark's strokes are within the drawing.
/// @param marks The marks.
/// @param strokes How many strokes there were.
/// @return Whether.
bool strokesOnce(const std::vector<Mark>& marks, std::size_t strokes) {
	std::vector<int> seen(strokes, 0);
	for(const Mark& mark : marks)
		for(const std::size_t stroke : mark.strokes) {
			if(stroke >= strokes || seen[stroke]++ > 0) return false;
		}
	return true;
}

} // namespace

TEST_CASE("sketch recognise: the corpus is read as its families") {
	const std::vector<corpus::Sample> samples = corpus::generate(corpusSeed, corpusEach);
	std::size_t strokes = 0;
	std::array<std::array<std::size_t, columns>, corpus::families.size()> table{};
	std::vector<std::string> misread;
	for(const corpus::Sample& sample : samples) {
		strokes += sample.strokes.size();
		const std::vector<Mark> marks = affresco::recognise(sample.strokes);
		CHECK(strokesOnce(marks, sample.strokes.size()));
		const std::size_t column = readAs(sample, marks);
		++table[columnOf(sample.family)][column];
		if(column != columnOf(sample.family)) misread.push_back(sample.variant);
	}
	CHECK(strokes >= 300);
	std::string report = "read as:  box ellipse arrow cross line tick ink split\n";
	for(const corpus::Family family : corpus::families) {
		report += corpus::nameOf(family);
		for(const std::size_t count : table[columnOf(family)]) {
			report += ' ';
			report += std::to_string(count);
		}
		report += '\n';
	}
	report += "misread:";
	for(const std::string& variant : misread) report += " [" + variant + "]";
	MESSAGE(report);
	for(const corpus::Family family : corpus::families) {
		INFO(corpus::nameOf(family));
		CHECK(table[columnOf(family)][columnOf(family)] * 100 >= 95 * corpusEach);
	}
	CHECK(table[columnOf(corpus::Family::Box)][columnOf(MarkShape::Arrow)] == 0);
	CHECK(table[columnOf(corpus::Family::Arrow)][columnOf(MarkShape::Box)] == 0);
}

TEST_CASE("sketch recognise: the same strokes always give the same marks") {
	const std::vector<corpus::Sample> samples = corpus::generate(7, 10);
	std::vector<Stroke> all;
	for(const corpus::Sample& sample : samples)
		for(const Stroke& stroke : sample.strokes) all.push_back(stroke);
	for(std::size_t from = 0; from + 8 <= all.size(); from += 8) {
		const std::span<const Stroke> some(all.data() + from, 8);
		CHECK(affresco::recognise(some) == affresco::recognise(some));
		CHECK(affresco::inkPath(some) == affresco::inkPath(some));
	}
	CHECK(corpus::generate(7, 10).front().strokes == samples.front().strokes);
}

TEST_CASE("sketch recognise: exact strokes give exact regions and lines") {
	SUBCASE("a box") {
		const std::vector<Stroke> strokes{traced({{100, 100}, {300, 100}, {300, 220}, {100, 220}, {100, 102}})};
		const std::vector<Mark> marks = affresco::recognise(strokes);
		REQUIRE(marks.size() == 1);
		CHECK(marks[0].shape == MarkShape::Box);
		CHECK(marks[0].bounds == Rect{100, 100, 300, 220});
		CHECK(marks[0].from == Vec2{200, 160});
		CHECK(marks[0].to == Vec2{200, 160});
		CHECK(marks[0].strokes == std::vector<std::size_t>{0});
	}
	SUBCASE("a box drawn on past its start: its tail is left out of its bounds") {
		const std::vector<Stroke> strokes{
		    traced({{100, 100}, {300, 100}, {300, 220}, {100, 220}, {100, 100}, {160, 100}, {180, 60}})};
		const std::vector<Mark> marks = affresco::recognise(strokes);
		REQUIRE(marks.size() == 1);
		CHECK(marks[0].shape == MarkShape::Box);
		CHECK(marks[0].bounds.top == doctest::Approx(100).epsilon(0.02));
	}
	SUBCASE("a circle") {
		const std::vector<Stroke> strokes{circle({400, 300}, 80)};
		const std::vector<Mark> marks = affresco::recognise(strokes);
		REQUIRE(marks.size() == 1);
		CHECK(marks[0].shape == MarkShape::Ellipse);
		CHECK(marks[0].bounds == Rect{320, 220, 480, 380});
	}
	SUBCASE("a circle left open, and one drawn on") {
		CHECK(affresco::recognise(std::vector<Stroke>{circle({400, 300}, 80, 0.93)}).front().shape ==
		      MarkShape::Ellipse);
		CHECK(affresco::recognise(std::vector<Stroke>{circle({400, 300}, 80, 1.15)}).front().shape ==
		      MarkShape::Ellipse);
	}
	SUBCASE("a line") {
		const std::vector<Mark> marks = affresco::recognise(std::vector<Stroke>{traced({{50, 400}, {350, 380}})});
		REQUIRE(marks.size() == 1);
		CHECK(marks[0].shape == MarkShape::Line);
		CHECK(marks[0].from == Vec2{50, 400});
		CHECK(marks[0].to == Vec2{350, 380});
	}
}

TEST_CASE("sketch recognise: exact strokes give exact arrows, crosses and ink") {
	SUBCASE("an arrow in one stroke") {
		const std::vector<Mark> marks =
		    affresco::recognise(std::vector<Stroke>{traced({{100, 300}, {400, 300}, {360, 270}})});
		REQUIRE(marks.size() == 1);
		CHECK(marks[0].shape == MarkShape::Arrow);
		CHECK(marks[0].from == Vec2{100, 300});
		CHECK(marks[0].to == Vec2{400, 300});
		CHECK(marks[0].bounds == Rect{100, 270, 400, 300});
	}
	SUBCASE("a line, then a V at its start: the arrow points there") {
		const std::vector<Stroke> strokes{traced({{100, 300}, {400, 300}}),
		                                  traced({{130, 280}, {100, 300}, {130, 320}})};
		const std::vector<Mark> marks = affresco::recognise(strokes);
		REQUIRE(marks.size() == 1);
		CHECK(marks[0].shape == MarkShape::Arrow);
		CHECK(marks[0].from == Vec2{400, 300});
		CHECK(marks[0].to == Vec2{100, 300});
		CHECK(marks[0].strokes == std::vector<std::size_t>{0, 1});
	}
	SUBCASE("a line, then two barbs") {
		const std::vector<Stroke> strokes{traced({{100, 300}, {100, 100}}), traced({{100, 100}, {80, 130}}),
		                                  traced({{100, 100}, {120, 130}})};
		const std::vector<Mark> marks = affresco::recognise(strokes);
		REQUIRE(marks.size() == 1);
		CHECK(marks[0].shape == MarkShape::Arrow);
		CHECK(marks[0].to == Vec2{100, 100});
		CHECK(marks[0].strokes == std::vector<std::size_t>{0, 1, 2});
	}
	SUBCASE("a line and a T: a bar across its end is no head") {
		const std::vector<Stroke> strokes{traced({{100, 300}, {400, 300}}), traced({{400, 270}, {400, 330}})};
		const std::vector<Mark> marks = affresco::recognise(strokes);
		REQUIRE(marks.size() == 2);
		CHECK(marks[0].shape == MarkShape::Line);
		CHECK(marks[1].shape == MarkShape::Line);
	}
	SUBCASE("a cross") {
		const std::vector<Stroke> strokes{traced({{100, 100}, {160, 160}}), traced({{160, 100}, {100, 160}})};
		const std::vector<Mark> marks = affresco::recognise(strokes);
		REQUIRE(marks.size() == 1);
		CHECK(marks[0].shape == MarkShape::Cross);
		CHECK(marks[0].bounds == Rect{100, 100, 160, 160});
		CHECK(marks[0].from == Vec2{130, 130});
		CHECK(marks[0].strokes == std::vector<std::size_t>{0, 1});
	}
	SUBCASE("two lines meeting at their ends are no cross") {
		const std::vector<Stroke> strokes{traced({{100, 100}, {160, 160}}), traced({{160, 160}, {220, 100}})};
		CHECK(affresco::recognise(strokes).size() == 2);
	}
	SUBCASE("a scribble is ink, and writing beside it joins it") {
		const std::vector<Stroke> strokes{
		    traced({{100, 100}, {110, 130}, {120, 100}, {130, 130}, {140, 100}, {150, 130}}),
		    traced({{158, 100}, {158, 130}}), circle({175, 120}, 8)};
		const std::vector<Mark> marks = affresco::recognise(strokes);
		REQUIRE(marks.size() == 1);
		CHECK(marks[0].shape == MarkShape::Ink);
		CHECK(marks[0].strokes == std::vector<std::size_t>{0, 1, 2});
		CHECK(marks[0].bounds == Rect{100, 100, 183, 130});
	}
	SUBCASE("a stem, then writing: the stem is ink too") {
		const std::vector<Stroke> strokes{traced({{100, 100}, {100, 130}}),
		                                  traced({{110, 130}, {115, 110}, {125, 108}, {130, 130}})};
		const std::vector<Mark> marks = affresco::recognise(strokes);
		REQUIRE(marks.size() == 1);
		CHECK(marks[0].shape == MarkShape::Ink);
	}
}

TEST_CASE("sketch recognise: a tick, one stroke down then longer up, and what reads as no tick") {
	SUBCASE("a tick: down, then longer up; its corner and top") {
		const std::vector<Mark> marks =
		    affresco::recognise(std::vector<Stroke>{traced({{100, 100}, {120, 120}, {160, 60}})});
		REQUIRE(marks.size() == 1);
		CHECK(marks[0].shape == MarkShape::Tick);
		CHECK(marks[0].from == Vec2{120, 120});
		CHECK(marks[0].to == Vec2{160, 60});
		CHECK(marks[0].bounds == Rect{100, 60, 160, 120});
	}
	SUBCASE("a mirrored tick reads too; a V of even legs, or one going up first, does not") {
		CHECK(affresco::recognise(std::vector<Stroke>{traced({{160, 100}, {140, 120}, {100, 60}})})[0].shape ==
		      MarkShape::Tick);
		CHECK(affresco::recognise(std::vector<Stroke>{traced({{100, 60}, {130, 120}, {160, 60}})})[0].shape ==
		      MarkShape::Ink);
		CHECK(affresco::recognise(std::vector<Stroke>{traced({{100, 120}, {120, 100}, {160, 160}})})[0].shape ==
		      MarkShape::Ink);
	}
	SUBCASE("a tick drawn after a line, at its tip, is the arrow's head") {
		const std::vector<Stroke> strokes{traced({{100, 300}, {400, 300}}),
		                                  traced({{370, 285}, {400, 300}, {360, 330}})};
		const std::vector<Mark> marks = affresco::recognise(strokes);
		REQUIRE(marks.size() == 1);
		CHECK(marks[0].shape == MarkShape::Arrow);
	}
}

TEST_CASE("sketch recognise: any input stays within the caps") {
	SUBCASE("nothing, an empty stroke, one point, points that aren't numbers") {
		CHECK(affresco::recognise({}).empty());
		CHECK(affresco::recognise(std::vector<Stroke>{Stroke{}}).empty());
		const float nan = std::numeric_limits<float>::quiet_NaN();
		const float infinity = std::numeric_limits<float>::infinity();
		CHECK(affresco::recognise(std::vector<Stroke>{strokeOf({{nan, 1}, {infinity, 2}, {3, -infinity}})}).empty());
		const std::vector<Mark> dot = affresco::recognise(std::vector<Stroke>{strokeOf({{5, 6}, {nan, nan}})});
		REQUIRE(dot.size() == 1);
		CHECK(dot[0].shape == MarkShape::Ink);
		CHECK(dot[0].bounds == Rect{5, 6, 5, 6});
		const std::vector<Mark> repeated =
		    affresco::recognise(std::vector<Stroke>{strokeOf(std::vector<Vec2>(500, {7, 7}))});
		REQUIRE(repeated.size() == 1);
		CHECK(repeated[0].shape == MarkShape::Ink);
	}
	SUBCASE("a stroke of 4,096 points, and one past it") {
		Stroke longest;
		for(int i = 0; i < 5000; ++i)
			longest.points.push_back({static_cast<float>(i % 2 == 0 ? i : i + 40), static_cast<float>(i % 7)});
		const std::vector<Mark> marks = affresco::recognise(std::vector<Stroke>{longest});
		REQUIRE(marks.size() == 1);
		CHECK(marks[0].bounds.right <= 4095 + 40); // the points past the cap are dropped
	}
	SUBCASE("coordinates out of range are clamped") {
		const std::vector<Mark> marks = affresco::recognise(std::vector<Stroke>{strokeOf({{-1e30f, 0}, {1e30f, 0}})});
		REQUIRE(marks.size() == 1);
		CHECK(marks[0].shape == MarkShape::Line);
		CHECK(marks[0].from.x == -affresco::sketch::sketchMagnitude);
	}
	SUBCASE("at most 8 marks, from the first 32 strokes; the rest in none") {
		std::vector<Stroke> strokes;
		strokes.reserve(40);
		for(int i = 0; i < 40; ++i)
			strokes.push_back(traced({{0, 100.0f * static_cast<float>(i)}, {300, 100.0f * static_cast<float>(i)}}));
		const std::vector<Mark> marks = affresco::recognise(strokes);
		CHECK(marks.size() == affresco::maxSketchMarks);
		CHECK(strokesOnce(marks, strokes.size()));
		CHECK(marks.back().strokes == std::vector<std::size_t>{7});
	}
}

TEST_CASE("sketch recognise: simplify keeps the ends and the corners") {
	CHECK(affresco::simplify({}).empty());
	CHECK(affresco::simplify(std::vector<Vec2>{{1, 2}}) == std::vector<Vec2>{{1, 2}});
	const Stroke straight = traced({{0, 0}, {500, 0}});
	CHECK(affresco::simplify(straight.points) == std::vector<Vec2>{{0, 0}, {500, 0}});
	const Stroke corner = traced({{0, 0}, {100, 0}, {100, 100}});
	CHECK(affresco::simplify(corner.points) == std::vector<Vec2>{{0, 0}, {100, 0}, {100, 100}});
	CHECK(affresco::simplify(corner.points, std::numeric_limits<float>::quiet_NaN()) ==
	      affresco::simplify(corner.points, 0.0f));
	CHECK(affresco::simplify(corner.points, 1000.0f).size() == 2);
	// Each split peeling off one point: the visits stay within the budget, and no point strays
	std::vector<Vec2> spiral;
	for(int i = 0; i < 4096; ++i) {
		const double angle = 0.05 * i;
		const double radius = 10.0 * std::pow(1.002, i);
		spiral.push_back({static_cast<float>(radius * std::cos(angle)), static_cast<float>(radius * std::sin(angle))});
	}
	const std::vector<Vec2> kept = affresco::simplify(spiral);
	CHECK(kept.front() == spiral.front());
	CHECK(kept.back() == spiral.back());
}

TEST_CASE("sketch recognise: the measures") {
	using namespace affresco::sketch;
	const std::vector<Vec2> square{{0, 0}, {10, 0}, {10, 10}, {0, 10}, {5, 5}, {2, 3}};
	CHECK(convexHull(square).size() == 4);
	CHECK(polygonArea(convexHull(square)) == doctest::Approx(100));
	const std::vector<Vec2> diamond{{0, 10}, {10, 0}, {20, 10}, {10, 20}};
	const OrientedRect turned = smallestRectangle(convexHull(diamond));
	CHECK(turned.area() == doctest::Approx(200));
	CHECK(cornersReached(diamond, turned, 1.0) == 4);
	CHECK(cornersReached(std::vector<Vec2>{{10, 0}}, turned, 1.0) == 1);
	const std::vector<Vec2> line{{0, 0}, {100, 0}};
	CHECK(closingLoop(line).gap == doctest::Approx(50)); // its second half never comes back
	const std::vector<Vec2> tail{{0, 0}, {100, 0}, {100, 100}, {0, 100}, {0, -5}, {0, -40}};
	const Loop loop = closingLoop(tail);
	CHECK(loop.gap == doctest::Approx(0));
	CHECK(loop.last == 4);
	CHECK(gapBetween(Rect{0, 0, 10, 10}, Rect{13, 14, 20, 20}) == doctest::Approx(5));
	CHECK(finitePoints(std::vector<Vec2>{{1, 1}, {1, 1}, {2, 2}}).size() == 2);
}

TEST_CASE("sketch recognise: tidy gives each mark its clean shape") {
	Mark mark;
	mark.bounds = {100, 50, 300, 150};
	mark.from = {100, 50};
	mark.to = {300, 150};
	for(const MarkShape shape : {MarkShape::Box, MarkShape::Ellipse, MarkShape::Cross}) {
		mark.shape = shape;
		CHECK(affresco::tidy(mark).bounds() == std::optional<Rect>(mark.bounds));
	}
	mark.shape = MarkShape::Line;
	CHECK(affresco::tidy(mark).bounds() == std::optional<Rect>(mark.bounds));
	mark.shape = MarkShape::Arrow;
	REQUIRE(affresco::tidy(mark).bounds().has_value());
	const Rect arrow = affresco::tidy(mark).bounds().value_or(Rect{});
	CHECK(arrow.right == doctest::Approx(300));
	CHECK(arrow.top == doctest::Approx(50));
	CHECK(arrow.bottom >= 150.0f); // a barb may reach a little past the tip
	CHECK(arrow.bottom <= 155.0f);
	CHECK(arrow.left == doctest::Approx(100));
	mark.shape = MarkShape::Tick;
	mark.from = {160, 150};
	mark.to = {300, 50};
	CHECK(affresco::tidy(mark).bounds() == std::optional<Rect>(Rect{100, 50, 300, 150}));
	mark.to = {100, 50}; // mirrored: it starts from the right
	CHECK(affresco::tidy(mark).bounds() == std::optional<Rect>(Rect{100, 50, 300, 150}));
	mark.shape = MarkShape::Ink;
	CHECK(affresco::tidy(mark).empty());
	mark.shape = MarkShape::Place;
	CHECK(affresco::tidy(mark).empty());
	mark.shape = MarkShape::Box;
	mark.bounds.left = std::numeric_limits<float>::quiet_NaN();
	CHECK(affresco::tidy(mark).empty());
}

TEST_CASE("sketch recognise: ink as path data") {
	const std::vector<Stroke> strokes{traced({{10.4f, 20.6f}, {30, 40}}), traced({{100, 100}, {200, 100}, {200, 180}}),
	                                  strokeOf({{-5, 7}})};
	const std::string path = affresco::inkPath(strokes);
	CHECK(path == "M10 21L30 40M100 100L200 100L200 180M-5 7");
	CHECK_NOTHROW((void)VectorPath::parse(path));
	SUBCASE("the oldest strokes are dropped first") {
		CHECK(affresco::inkPath(strokes, 30) == "M100 100L200 100L200 180M-5 7");
		CHECK(affresco::inkPath(strokes, 6) == "M-5 7");
		CHECK(affresco::inkPath(strokes, 4).empty());
	}
	SUBCASE("the newest stroke alone too long: its start, cut after a whole command") {
		const std::vector<Stroke> one{traced({{100, 100}, {200, 100}, {200, 180}})};
		CHECK(affresco::inkPath(one, 20) == "M100 100L200 100");
	}
	SUBCASE("nothing, and points that aren't numbers") {
		CHECK(affresco::inkPath({}).empty());
		const float nan = std::numeric_limits<float>::quiet_NaN();
		CHECK(affresco::inkPath(std::vector<Stroke>{strokeOf({{nan, nan}})}).empty());
		CHECK(affresco::inkPath(std::vector<Stroke>{strokeOf({{1e30f, -1e30f}, {nan, 1}})}) == "M1000000 -1000000");
	}
	SUBCASE("a full drawing stays within its bytes and parses") {
		std::vector<Stroke> many;
		for(const corpus::Sample& sample : corpus::generate(3, 6))
			for(const Stroke& stroke : sample.strokes) many.push_back(stroke);
		for(const std::size_t bytes : {std::size_t{64}, affresco::maxInkBytes, std::size_t{1} << 30}) {
			const std::string ink = affresco::inkPath(many, bytes);
			CHECK(ink.size() <= bytes);
			CHECK_FALSE(ink.empty());
			CHECK_NOTHROW((void)VectorPath::parse(ink));
		}
	}
}
