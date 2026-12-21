#pragma once

/// @file
/// Sketches: the engine's record of a drawing the person made with a `"pick": "sketch"` step (SCREEN_FORMAT.md,
/// "Pointing at a node"): its marks as places and parts of the tree, and its ink, which only the engine's table keeps.

#include "affresco/core/Json.hpp"
#include "affresco/render/Sketch.hpp"

#include <cstddef>

namespace affresco::format {

struct Engine;

/// The largest a drawing's record is, as JSON, its ink included.
inline constexpr std::size_t maxSketchRecordBytes = std::size_t{8} << 10;

/// The record of a drawing, without its id: `{"kind": "sketch", "revision", "window", "marks", "words", "ink"}`,
/// each mark its shape, its bounds and what it marks (placesFor(), partsUnder()). It never evaluates a binding, reads
/// the state or copies what a panel shows. Call it while the drawing's callback runs: a Place mark's container is
/// valid only then. Not built yet: null.
/// @param engine The runtime, its window laid out.
/// @param drawn The drawing (Window::sketch()).
/// @return The record (at most maxSketchRecordBytes as JSON), or null for none.
[[nodiscard]] json describeSketch(Engine& engine, const Sketch& drawn);

/// A drawing's record as the state and a request get it: without its ink, which stays in the engine's table.
/// @param record A record describeSketch() made.
/// @return It without "ink".
[[nodiscard]] json withoutInk(json record);

} // namespace affresco::format
