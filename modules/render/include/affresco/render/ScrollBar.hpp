#pragma once
/// @file
/// ScrollBar: the geometry of a scroll bar, shared by every panel that shows one. It says where the thumb is, where a
/// press takes the bar and what offset a thumb's place stands for; the window does the rest (dragging, paging).

#include "affresco/render/Color.hpp"
#include "affresco/render/Geometry.hpp"

#include <cstdint>

namespace affresco {

class Painter;

/// A scroll bar: what a panel scrolls along one axis, and how it shows it. A panel describes its bar when asked
/// (Panel::scrollBar()), so a bar never outlives what it stands for.
struct ScrollBar {
	/// The way a bar scrolls.
	enum class Axis : std::uint8_t {
		Vertical,   ///< Up and down: along the right edge.
		Horizontal, ///< Left and right: along the bottom edge.
	};
	/// The thumb's place along the bar.
	struct Thumb {
		float start = 0;  ///< Its top or left edge.
		float length = 0; ///< Its length.
	};

	Rect area{};                ///< What shows the content, in the panel's space: the bar is inside its edge.
	float content = 0;          ///< The content's whole length along the axis.
	float offset = 0;           ///< How far the content is scrolled from its start.
	Axis axis = Axis::Vertical; ///< The way it scrolls.
	Color color{};              ///< The thumb's colour at rest.
	bool rounded = false;       ///< Whether the thumb has round ends, and lands on whole pixels.
	bool atRest = true;         ///< Whether it shows without the pointer near it.

	/// The length of what shows the content, along the axis.
	[[nodiscard]] float view() const noexcept;
	/// The largest offset: 0 when everything fits.
	[[nodiscard]] float reach() const noexcept;
	/// Whether there is something to scroll.
	[[nodiscard]] bool scrolls() const noexcept { return view() > 0.0f && content > view() + 0.5f; }
	/// Where a press takes the bar rather than what is under it. It is narrower in a thin area (a strip of tabs), so
	/// that most of it stays the content's.
	[[nodiscard]] Rect zone() const noexcept;
	/// Where the thumb is.
	/// @param active Whether the pointer is near the bar, or holds it: its thumb is then never too short to take.
	/// @return Its place, in the panel's space.
	[[nodiscard]] Thumb thumb(bool active) const noexcept;
	/// The offset that puts an active thumb at a place.
	/// @param start The thumb's top or left edge, in the panel's space; it may be past the ends.
	/// @return The offset, from 0 to reach().
	[[nodiscard]] float offsetAt(float start) const noexcept;
	/// The coordinate of a point along the axis.
	/// @param point The point.
	/// @return Its y for a vertical bar, else its x.
	[[nodiscard]] float along(Vec2 point) const noexcept { return axis == Axis::Vertical ? point.y : point.x; }
	/// Draws the thumb: thin at rest, wider and stronger when active. Nothing when everything fits.
	/// @param painter Where.
	/// @param active Whether the pointer is near the bar, or holds it.
	void paint(Painter& painter, bool active) const;
};

} // namespace affresco
