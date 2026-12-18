#pragma once

/// @file
/// The collections of a running screen (Runtime::collections(), RuntimeShapes.cpp), found on demand from the
/// records of its built panels: every `repeat` whose items are objects or numbers, grouped by an outer `repeat` when
/// a field of its items names the outer row, and every `list`, `table` and `tree` node's items.

#include "affresco/format/Shapes.hpp"

#include <vector>

namespace affresco {
class Panel;
} // namespace affresco

namespace affresco::format {

struct Engine;

namespace shapes {

/// One collection, and every panel that holds part of it.
struct Found {
	Collection collection{};             ///< The collection.
	std::vector<const Panel*> holders{}; ///< The panels its items are built in (each instance's parent, or the node).
};

/// Finds the collections of the screen as it is now, in document order, with their shapes. Reads the records and
/// evaluates, where a list isn't built, its `in`, without recording what it read; changes nothing. It all spends
/// one work budget, as an update does: what runs out of it reads as null.
/// @param engine The runtime, built.
/// @return Them, those whose node says `"shape": false` left out, and so are the app's commands (menus, bars,
/// palettes and keys: shapes::isCommandList()) and the lists in their rows, unless their node writes a shape; empty
/// before the screen is built.
[[nodiscard]] std::vector<Found> findCollections(Engine& engine);

} // namespace shapes

} // namespace affresco::format
