/// @file
/// Window's scroll bars: the bar under the pointer (wider while it is there), dragging its thumb, and a press beside
/// it, which pages while it is held; for a finger, the bars of what it scrolls, while it does. The panels only say
/// where their bars are (Panel::scrollBar()).

#include "affresco/render/Window.hpp"

#include "Touching.hpp"

#include <array>
#include <cmath>
#include <optional>
#include <utility>

namespace affresco {

namespace {

constexpr double pageDelayMs = 350.0; ///< How long a press beside the thumb is held before it pages again.
constexpr double pageEveryMs = 60.0;  ///< Between the pages that follow.
constexpr double lingerMs = 600.0;    ///< How long the bars of what a finger scrolled stay.

/// Which way a press beside the thumb goes. Paging, rather than going straight there, is decided here and in
/// Window::pageScrollBar().
/// @param bar The bar.
/// @param at The pointer, along the bar.
/// @return -1 towards the start, 1 towards the end, 0 on the thumb.
[[nodiscard]] int sideOf(const ScrollBar& bar, float at) noexcept {
	const auto [start, length] = bar.thumb(true);
	return at < start ? -1 : at >= start + length ? 1 : 0;
}

} // namespace

bool Window::isScrollBarActive(const Panel& panel, ScrollBar::Axis axis) const noexcept {
	return barUse_.panel == &panel && barUse_.axis == axis;
}

bool Window::showsScrollBars(const Panel& panel) const noexcept {
	return pointerDevice_ != InputDevice::Touch || (touching_ && touching_->scrolled == &panel);
}

void Window::showWhileScrolled(Panel* panel) {
	if(!touching_) return;
	Touching& touch = *touching_;
	cancelTimer(std::exchange(touch.barTimer, 0));
	Panel* const before = std::exchange(touch.scrolled, panel);
	if(before != panel) {
		if(before) before->invalidatePaint();
		if(panel) panel->invalidatePaint();
	}
	if(panel)
		touch.barTimer = setTimer(lingerMs, [this] {
			touching_->barTimer = 0;
			showWhileScrolled(nullptr);
		});
}

void Window::offerScrollBar(Panel* hit, Vec2 position) {
	constexpr std::array axes{ScrollBar::Axis::Vertical, ScrollBar::Axis::Horizontal};
	if(pointerDevice_ == InputDevice::Touch) return showScrollBar(nullptr, ScrollBar::Axis::Vertical);
	// The innermost bar under the pointer; what an overlay was opened from isn't under it
	for(Panel* panel = hit; panel; panel = panel->isOverlay() ? nullptr : panel->parent()) {
		for(const ScrollBar::Axis axis : axes) {
			const std::optional<ScrollBar> bar = panel->scrollBar(axis);
			if(!bar || !bar->scrolls()) continue;
			const std::optional<Vec2> local = panel->toLocal(position);
			if(local && bar->zone().contains(*local)) return showScrollBar(panel, axis);
		}
	}
	showScrollBar(nullptr, ScrollBar::Axis::Vertical);
}

void Window::showScrollBar(Panel* panel, ScrollBar::Axis axis) {
	if(barUse_.panel == panel && barUse_.axis == axis) return;
	if(barUse_.panel) barUse_.panel->invalidatePaint();
	barUse_.panel = panel;
	barUse_.axis = axis;
	if(panel) panel->invalidatePaint();
	updateCursor();
}

std::optional<ScrollBar> Window::heldScrollBar() const {
	// With a question or a tool on, a bar held stays where it is until it is let go
	if(!barUse_.panel || asking_ || picking_ || sketching_ || choosing_ || sculpting_ || tool_ != Tool::Use)
		return std::nullopt;
	const std::optional<ScrollBar> bar = barUse_.panel->scrollBar(barUse_.axis);
	return bar && bar->scrolls() ? bar : std::nullopt;
}

bool Window::scrollBarMove(Vec2 position) {
	if(!barUse_.held) {
		// Something else being dragged keeps the pointer; the Toolbox and the frame cover the app
		if(grabbed_ || overOverlays(position)) showScrollBar(nullptr, ScrollBar::Axis::Vertical);
		else offerScrollBar(panelAt(position), position);
		return false;
	}
	updateLayout();
	const std::optional<ScrollBar> bar = heldScrollBar();
	if(!bar || !barUse_.dragging) return true; // held beside the thumb: it pages towards where the pointer is now
	const std::optional<Vec2> local = barUse_.panel->toLocal(position);
	if(local) barUse_.panel->scrollBarTo(barUse_.axis, bar->offsetAt(bar->along(*local) - barUse_.grip));
	return true;
}

bool Window::scrollBarButton(const MouseButtonEvent& event, Panel* hit) {
	if(barUse_.held) {
		if(event.action == Action::Release && event.button == barUse_.button) releaseScrollBar();
		return heardBesideBar(event);
	}
	if(event.action != Action::Press || grabbed_ || !hit) return false;
	offerScrollBar(hit, event.position);
	const std::optional<ScrollBar> bar = barUse_.panel ? barUse_.panel->scrollBar(barUse_.axis) : std::nullopt;
	if(!bar) return false;
	const std::optional<Vec2> local = barUse_.panel->toLocal(event.position);
	if(!local) return false;

	cancelTooltip();
	keyInput_ = false;
	barUse_.held = true;
	barUse_.button = event.button;
	barUse_.dragging = false;
	if(event.button != MouseButton::Left)
		return heardBesideBar(event); // it does nothing, and nothing under it hears it
	const float at = bar->along(*local);
	barUse_.side = sideOf(*bar, at);
	barUse_.dragging = barUse_.side == 0;
	barUse_.grip = at - bar->thumb(true).start;
	if(!barUse_.dragging) pageScrollBar(pageDelayMs);
	return heardBesideBar(event);
}

bool Window::heardBesideBar(const MouseButtonEvent& event) {
	if(!asking_) onMouseButton(event);
	return true;
}

void Window::pageScrollBar(double nextMs) {
	barUse_.timer = 0;
	updateLayout();
	if(const std::optional<ScrollBar> bar = heldScrollBar()) {
		const std::optional<Vec2> local = barUse_.panel->toLocal(cursor_);
		if(local && sideOf(*bar, bar->along(*local)) == barUse_.side)
			barUse_.panel->scrollBarTo(barUse_.axis, bar->offset + static_cast<float>(barUse_.side) * bar->view());
	}
	// It goes on while it is held, so the content follows a pointer that moves further along
	if(barUse_.held && barUse_.panel) barUse_.timer = setTimer(nextMs, [this] { pageScrollBar(pageEveryMs); });
}

void Window::releaseScrollBar() {
	cancelTimer(std::exchange(barUse_.timer, 0));
	barUse_.held = barUse_.dragging = false;
	if(asking_ || picking_ || sketching_ || choosing_ || sculpting_ || tool_ != Tool::Use)
		return showScrollBar(nullptr, ScrollBar::Axis::Vertical);
	// The pointer may have left the bar, or what is under it have moved, while it was held
	Panel* hit = overOverlays(cursor_) ? nullptr : panelAt(cursor_);
	offerScrollBar(hit, cursor_);
	setHovered(hit);
}

} // namespace affresco
