#pragma once

/// @file
/// @brief detail::ChildMarks: what a container of many children keeps so that a layout pass visits only the children
/// that changed, instead of reading every one (see Panel::layoutChildren()).

#include "affresco/render/Geometry.hpp"
#include "affresco/render/Layout.hpp"

#include "layout/Flex.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

namespace affresco {

class Panel;

namespace detail {

/// @brief A container gets its marks once it has this many children; smaller ones read every child, which costs
/// little.
inline constexpr std::size_t markedChildren = 16;

/// @brief No child index: no child-list edit since the last arrange.
inline constexpr std::size_t noEdit = std::numeric_limits<std::size_t>::max();

/// @brief What a stack arranged its children with: a line placed with the same can be continued.
struct LineInputs {
	FlexOptions options;             ///< The container it was placed in.
	bool row = false;                ///< Whether it was a row.
	std::optional<CrossAlign> align; ///< The stack's alignment across.
	Vec2 size;                       ///< The stack's content size the children were measured against.
	std::uint64_t generation = 0;    ///< The window's measure generation.

	/// @brief Whether two are the same.
	/// @param other The other.
	/// @return Whether they are.
	[[nodiscard]] bool operator==(const LineInputs& other) const = default;
};

/// @brief What a stack's last arrange placed, kept so that an edit at the end continues it (see Stack::arrange()).
struct ArrangedLine {
	bool alone = false;        ///< Every child was placed, each alone (detail::placesEachAlone()): it can be continued.
	LineInputs inputs;         ///< What it was placed with.
	std::vector<float> starts; ///< Where each child starts along, then where the next would: one per child, +1.
};

/// @brief The marks of a container of many children, allocated on demand (a leaf pays only its pointer).
///
/// The invariant: a child whose layoutDirty_ or layoutBelow_ is set is in @ref listed (its listed_ flag says so, and
/// it is there once). A listed child may be clean: visiting it costs a comparison. Every pointer in @ref listed and
/// @ref visiting is a current child: each function that takes a child away takes it out first.
struct ChildMarks {
	std::vector<Panel*> listed;   ///< The children listed since the last walk, each once.
	std::vector<Panel*> visiting; ///< The list a walk goes through (null where a child left meanwhile).

	Rect origin;                      ///< The origin the last walk gave the children.
	Rect clip;                        ///< The clip it gave them.
	Vec2 inner;                       ///< The size it gave them (Panel::contentSize()).
	bool shown = false;               ///< Whether it gave them a shown parent.
	bool given = false;               ///< Whether a walk gave them those yet: until then every walk reads every child.
	bool lost = false;                ///< A child failed to be listed (no memory): the next walk reads every child.
	std::size_t overlays{};           ///< Children that are overlays or have one below (each child's countsOverlay_).
	std::size_t anchors{};            ///< Children with an anchor to another panel at or below them (countsAnchor_).
	std::uint64_t listedOnlyPass = 0; ///< The layout pass whose walk visited only the listed children.

	std::size_t lowestEdit = 0; ///< The lowest child index a child-list edit touched since the last arrange; noEdit.
	bool childChanged = true;   ///< A child laid out before was invalidated since the last arrange.
	ArrangedLine line;          ///< What the last arrange placed, if a stack's.
};

} // namespace detail
} // namespace affresco
