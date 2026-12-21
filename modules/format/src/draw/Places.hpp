#pragma once

/// @file
/// Places: what a region drawn on the window (a box, an ellipse, an arrow's head, a place marked with the keys) means
/// in the built tree: the parts it covers, and the places it marks (a container and where in it). It reads the built
/// tree only, never the state.

#include "affresco/core/Json.hpp"
#include "affresco/render/Geometry.hpp"

#include <cstddef>

namespace affresco::format {

struct Engine;

/// The most places one mark gives: the first reading and up to two alternatives, ranked.
inline constexpr std::size_t maxPlacesPerMark = 3;
/// The most parts one mark names (the parts it covers at least half of).
inline constexpr std::size_t maxPartsPerMark = 4;

/// The places a region marks, ranked: inside a row or a column, an index among its shown children
/// (Stack::indexAt()); inside a grid, a cell (Grid::cellAt()); inside any other container, an anchor (the nearest
/// corner or edge, an offset and a size); over nothing a node built, the screen's root as an anchor. Each place's
/// container is a pick record without its id (describePick()). Not built yet: none.
/// @param engine The runtime, its window laid out.
/// @param region The region, in window units.
/// @return `[place]`, at most maxPlacesPerMark, the first the likeliest.
[[nodiscard]] json placesFor(Engine& engine, Rect region);

/// The parts a region covers at least half of: the panels a node built (pickCandidate()), as pick records without
/// their ids (describePick()). Not built yet: none.
/// @param engine The runtime, its window laid out.
/// @param region The region, in window units.
/// @return `[record]`, at most maxPartsPerMark, the most covered first.
[[nodiscard]] json partsUnder(Engine& engine, Rect region);

} // namespace affresco::format
