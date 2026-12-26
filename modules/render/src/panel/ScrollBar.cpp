/// @file
/// ScrollBar: where a bar's thumb is, what takes a press, and its drawing.

#include "affresco/render/ScrollBar.hpp"

#include "affresco/render/Painter.hpp"

#include <algorithm>
#include <cmath>

namespace affresco {

namespace {

constexpr float restWidth = 4.0f;                  ///< The thumb's thickness at rest, in pixels.
constexpr float activeWidth = 8.0f;                ///< Its thickness with the pointer near it.
constexpr float edgeGap = 2.0f;                    ///< Between the thumb and the area's edge.
constexpr float restLength = 16.0f;                ///< The shortest thumb at rest.
constexpr float activeLength = 24.0f;              ///< The shortest thumb the pointer takes.
constexpr float zoneWidth = edgeGap + activeWidth; ///< How far from the edge a press takes the bar: what it draws.
constexpr float zoneShare = 0.125f;     ///< The most of the area's thickness that is the bar's, past its thumb at rest.
constexpr float activeStrength = 0.25f; ///< How much more opaque the thumb is with the pointer near it.

/// How far from the edge a press takes a bar.
/// @param area What shows the content.
/// @param axis The way it scrolls.
/// @return The distance, in pixels.
[[nodiscard]] float zoneOf(const Rect& area, ScrollBar::Axis axis) noexcept {
	const float across = axis == ScrollBar::Axis::Vertical ? area.width() : area.height();
	return std::clamp(across * zoneShare, restWidth + edgeGap, zoneWidth);
}

/// A band along the edge a bar is at.
/// @param area What shows the content.
/// @param axis The way it scrolls.
/// @param from Its start along the axis.
/// @param to Its end along the axis.
/// @param near How far its near side is from the edge.
/// @param far How far its far side is from the edge.
/// @return The band.
[[nodiscard]] Rect bandOf(const Rect& area, ScrollBar::Axis axis, float from, float to, float near,
                          float far) noexcept {
	if(axis == ScrollBar::Axis::Vertical) return {area.right - far, from, area.right - near, to};
	return {from, area.bottom - far, to, area.bottom - near};
}

} // namespace

float ScrollBar::view() const noexcept { return axis == Axis::Vertical ? area.height() : area.width(); }

float ScrollBar::reach() const noexcept { return std::max(content - view(), 0.0f); }

Rect ScrollBar::zone() const noexcept {
	const float start = axis == Axis::Vertical ? area.top : area.left;
	return bandOf(area, axis, start, start + view(), 0.0f, zoneOf(area, axis));
}

ScrollBar::Thumb ScrollBar::thumb(bool active) const noexcept {
	const float shown = view(), most = reach();
	const float start = axis == Axis::Vertical ? area.top : area.left;
	if(most <= 0.0f) return {start, shown};
	const float length = std::min(std::max(shown * shown / content, active ? activeLength : restLength), shown);
	return {start + offset / most * (shown - length), length};
}

float ScrollBar::offsetAt(float start) const noexcept {
	const float room = view() - thumb(true).length;
	if(room <= 0.0f) return 0.0f;
	const float from = start - (axis == Axis::Vertical ? area.top : area.left);
	return std::clamp(from / room, 0.0f, 1.0f) * reach();
}

void ScrollBar::paint(Painter& painter, bool active) const {
	if(!scrolls() || (!active && !atRest)) return;
	auto [start, length] = thumb(active);
	if(rounded) {
		start = std::round(start);
		length = std::round(length);
	}
	const float width = active ? std::min(activeWidth, zoneOf(area, axis) - edgeGap) : restWidth;
	const Rect place = bandOf(area, axis, start, start + length, edgeGap, edgeGap + width);
	const Color shade = active ? color.withAlpha(std::min(color.a + activeStrength, 1.0f)) : color;
	if(rounded || active) painter.fillRoundedRect(place, CornerRadii::all(width / 2.0f), shade);
	else painter.fillRect(place, shade);
}

} // namespace affresco
