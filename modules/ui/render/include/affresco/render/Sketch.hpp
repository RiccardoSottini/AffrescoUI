#pragma once

/// @file
/// Sketch: what the person drew on a window with the Toolbox's Draw (Window::sketch()): the strokes as drawn, and
/// the marks they were recognised as on the device (a box, an ellipse, an arrow, a cross, a line, or ink kept unread).
/// Pure functions: no window, no clock, the same strokes always give the same marks.

#include "affresco/render/Geometry.hpp"
#include "affresco/render/VectorPath.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace affresco {

class Panel;

/// The most strokes one drawing holds; a stroke past them isn't drawn.
inline constexpr std::size_t maxSketchStrokes = 32;
/// The most points one stroke holds; the pointer's moves past them are dropped.
inline constexpr std::size_t maxStrokePoints = 4096;
/// The closest two points of a stroke may be, in window units: a move nearer the last point is dropped.
inline constexpr float strokePointSpacing = 1.5f;
/// How far simplify() may move a stroke's line before recognising it, in window units (Ramer–Douglas–Peucker).
inline constexpr float strokeSimplifyTolerance = 2.0f;
/// The most marks one drawing gives.
inline constexpr std::size_t maxSketchMarks = 8;
/// The most bytes of ink one drawing keeps as path data (inkPath()).
inline constexpr std::size_t maxInkBytes = 4096;

/// One stroke: the pointer's way from a press to its release, in window units, no two points nearer than
/// strokePointSpacing.
struct Stroke {
	std::vector<Vec2> points{}; ///< The points, in the order drawn; at most maxStrokePoints.

	/// Equal when the points are.
	bool operator==(const Stroke&) const = default;
};

/// What a mark says.
enum class MarkShape : std::uint8_t {
	Box,     ///< A closed stroke with about four right-angled corners: *here*, this area.
	Ellipse, ///< Any other closed stroke: *here*, around this.
	Arrow,   ///< A straight stroke with a head: *from this to there*.
	Cross,   ///< Two short straight strokes crossing near their middles: *not this*.
	Line,    ///< A straight stroke without a head: *along here*, or *between these*.
	Tick,    ///< One stroke down, then a longer one up, as a check mark: *yes, this*, keep it as it is.
	Ink,     ///< Anything else (handwriting, a scribble): kept with its bounds, never read.
	Place    ///< A place the person marked with the keyboard (no stroke): a container and an index in it.
};

/// One mark of a drawing: strokes recognised as a shape (recognise()), or a place marked with the keys.
struct Mark {
	MarkShape shape = MarkShape::Ink;   ///< What it says.
	Rect bounds{};                      ///< Its box, in window units: the region it marks.
	Vec2 from{};                        ///< An arrow's or a line's start, a tick's corner; else its bounds' centre.
	Vec2 to{};                          ///< An arrow's head, a line's end, a tick's top; else its bounds' centre.
	std::vector<std::size_t> strokes{}; ///< The strokes it is made of (indexes of Sketch::strokes); none for a Place.
	const Panel* container = nullptr;   ///< A Place's container, valid only while the drawing's callback runs; else
	                                    ///< nullptr.
	std::size_t index = 0;              ///< A Place's index among its container's shown children (0: first).

	/// Equal when every member is.
	bool operator==(const Mark&) const = default;
};

/// A drawing, as Window::sketch() gives it once the person ends it.
struct Sketch {
	std::vector<Stroke> strokes{}; ///< The strokes, in the order drawn; at most maxSketchStrokes.
	std::vector<Mark> marks{};     ///< What they say, in the order drawn; at most maxSketchMarks.
	Vec2 window{};                 ///< The window's size when it was drawn, in window units.
};

/// Simplifies a stroke's line: Ramer–Douglas–Peucker, keeping its ends.
/// @param points The points.
/// @param tolerance How far the simplified line may stray from them, in window units.
/// @return The points kept, in order; as given when there are fewer than three.
[[nodiscard]] std::vector<Vec2> simplify(std::span<const Vec2> points, float tolerance = strokeSimplifyTolerance);

/// Recognises strokes as marks, on the device: closed strokes as boxes or ellipses, straight ones as lines or
/// arrows, two short crossing ones as a cross, the rest as ink. Deterministic: no clock, no randomness, no state.
/// @param strokes The strokes, in the order drawn.
/// @return The marks, in the order drawn, at most maxSketchMarks; every stroke is in at most one.
[[nodiscard]] std::vector<Mark> recognise(std::span<const Stroke> strokes);

/// The clean shape a mark is drawn as once recognised: a box, an ellipse, a straight arrow with its head, a cross,
/// a line. Ink and a Place have none.
/// @param mark The mark.
/// @return Its path, in window units; empty for none.
[[nodiscard]] VectorPath tidy(const Mark& mark);

/// The strokes as SVG path data, simplified, in window units rounded to whole numbers ("M10 20L30 40...").
/// @param strokes The strokes.
/// @param maxBytes The most bytes; the strokes drawn first are dropped first to fit.
/// @return The path data; empty for none.
[[nodiscard]] std::string inkPath(std::span<const Stroke> strokes, std::size_t maxBytes = maxInkBytes);

} // namespace affresco
