/// @file
/// Where a window is on the desktop, whether it stays on top and how much room its display has
/// (Window::setPosition(), Window::setFloating(), Window::workArea()): the platform's window does it; a headless window
/// only remembers it, and has no display. The frame around a part cut out of an app (Window::setFrame()) is
/// Frame.cpp's.

#include "Frame.hpp"
#include "platform/Platform.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

namespace affresco {

namespace {

constexpr float farthest = 1.0e6f; ///< How far from the origin a window goes, in screen units, at most.

} // namespace

Vec2 Window::position() const { return native_ ? native_->position() : position_; }

void Window::setPosition(Vec2 position) {
	if(!std::isfinite(position.x) || !std::isfinite(position.y)) return;
	const Vec2 kept{std::clamp(position.x, -farthest, farthest), std::clamp(position.y, -farthest, farthest)};
	if(native_) native_->setPosition(kept);
	else position_ = kept;
}

bool Window::isFloating() const { return native_ ? native_->isFloating() : floating_; }

void Window::setFloating(bool floating) {
	if(native_) native_->setFloating(floating);
	else floating_ = floating;
	if(!frame_) return;
	frame_->pinned = floating; // the pin toggle shows what was asked, even where the system can't keep it on top
	frame_->bar->markPinned(floating);
	requestLayout();
}

std::optional<Vec2> Window::workArea() const { return native_ ? native_->workArea() : std::nullopt; }

} // namespace affresco
