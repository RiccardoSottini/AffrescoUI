#pragma once

/// @file
/// Places: what a region drawn on the window (a box, an ellipse, an arrow's ends, a place marked with the keys) means
/// in the built tree: the parts it covers, and the places it marks (a container and where in it). It reads the built
/// tree and the document only, never the state's values.

#include "affresco/core/Json.hpp"
#include "affresco/render/Geometry.hpp"
#include "affresco/render/Sketch.hpp"

#include <cstddef>

namespace affresco {
class Panel;
} // namespace affresco

namespace affresco::format {

struct ViewEngine;

/// The most places one mark gives: the first reading and up to two alternatives, ranked.
inline constexpr std::size_t maxPlacesPerMark = 3;
/// The most parts one mark names (the parts it covers at least half of).
inline constexpr std::size_t maxPartsPerMark = 4;

/// The places a region marks, ranked. The first is read in the deepest container a node built that holds the
/// region's centre, past the parts the region covers (partsUnder()): inside a row or a column, an index among its
/// shown children (Stack::indexAt()), or "beside" a column's children when it is past their far edge; inside a
/// grid, a cell (Grid::cellAt()); inside any other container, an anchor (the nearest corner or edge, an offset and
/// a size); over nothing a node built, the screen's root as an anchor. Between the items of a repeat, the place is
/// a new item of the list (`list`, `roles`), never a node's index; inside a lens or a form, the container is the
/// nearest one written in the document the panel comes from, and `view` says which. The alternatives: the same
/// region read in the container's parent, then as an anchor in the container. Each place's container is a pick
/// record without its id (describePick()), cut to what names it.
/// @param engine The runtime, its window laid out.
/// @param region The region, in window units.
/// @param most The most places to give (at most maxPlacesPerMark count).
/// @return `[place]`, at most @p most, the first the likeliest; empty before the screen is built.
[[nodiscard]] json placesFor(ViewEngine& engine, Rect region, std::size_t most = maxPlacesPerMark);

/// The parts a region covers at least half of: the panels a node built (pickCandidate()), none inside another and
/// never the window's own root, as pick records without their ids (describePick()), cut to what names them.
/// @param engine The runtime, its window laid out.
/// @param region The region, in window units.
/// @return `[record]`, at most maxPartsPerMark, the most covered first.
[[nodiscard]] json partsUnder(ViewEngine& engine, Rect region);

/// The place a Place mark names: an index among a container's shown children, as placesFor() reads it.
/// @param engine The runtime, its window laid out.
/// @param container The container (Mark::container).
/// @param index The index among its shown children (Mark::index); past their count reads as the end.
/// @return The place, or null when no node built the container.
[[nodiscard]] json placeIn(ViewEngine& engine, const Panel& container, std::size_t index);

/// What an arrow starts at: the part a node built under its tail, or, over a container, the place there.
/// @param engine The runtime, its window laid out.
/// @param tail The arrow's start (Mark::from), in window units.
/// @return A part's record, a place, or null over nothing a node built.
[[nodiscard]] json arrowTail(ViewEngine& engine, Vec2 tail);

/// What an arrow points at: another mark when its head ends inside one (a box or an ellipse, the smallest first),
/// else the place under its head (placesFor()).
/// @param engine The runtime, its window laid out.
/// @param sketch The drawing.
/// @param arrow The arrow's index among the drawing's marks.
/// @return `{"mark": index}`, a place, or null over nothing a node built.
[[nodiscard]] json arrowHead(ViewEngine& engine, const Sketch& sketch, std::size_t arrow);

} // namespace affresco::format
