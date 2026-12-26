#pragma once

/// @file
/// detail::createHeadlessWindow and detail::ManualClock: a Window without a display or OpenGL, on a clock a
/// test moves by hand.
///
/// Internal for now (the unit tests reach it through the private include path). It is meant to become public API once
/// the maintainer agrees on its shape: see the PR of roadmap item 7.3.

#include "paint/Renderer.hpp"

#include "affresco/render/Clock.hpp"
#include "affresco/render/Window.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace affresco::detail {

/// A clock that moves only when told to, so tests decide when timers, tooltips, double clicks and
/// animations are due. Starts at 0.
class ManualClock final : public Clock {
public:
	[[nodiscard]] double seconds() const noexcept override { return seconds_; }

	/// Moves the time forward.
	/// @param milliseconds How far; negative values are ignored, as the clock never goes back.
	void advance(double milliseconds) noexcept {
		if(milliseconds > 0.0) seconds_ += milliseconds / 1000.0;
	}

private:
	double seconds_ = 0.0; ///< See seconds().
};

/// Creates a window with no display and no OpenGL: it routes input, keeps the focus, hover and capture, runs
/// timers and deferred tasks and lays out, but never draws (render() lays out, saveScreenshot() fails). Its clipboard
/// is its own, and it always counts as open. Needs no Application.
/// @param width Width in window units.
/// @param height Height in window units.
/// @param clock The clock its timers read; must outlive the window.
/// @param title The title.
/// @return The window, owned by the caller.
[[nodiscard]] std::unique_ptr<Window> createHeadlessWindow(int width, int height, const Clock& clock,
                                                           std::string title = "AffrescoUI");

/// The size in pixels of a picture of a window at a scale, as Window::saveScreenshot(path, scale) and
/// drawFromScratch draw it: lround(width * scale) by lround(height * scale).
/// @param width Width in window units.
/// @param height Height in window units.
/// @param scale Pixels per window unit.
/// @return The size, or std::nullopt if the scale isn't finite and above 0 or a side doesn't fit an int.
[[nodiscard]] std::optional<platform::PixelSize> scaledSize(int width, int height, float scale) noexcept;

/// Draws a window's current frame offscreen from nothing, at a fixed scale: every panel recorded afresh, no
/// retained geometry or damage used, nothing kept. What Window::saveScreenshot(path, scale) must give: the rendering
/// check compares the two, so a pixel a frame failed to redraw shows.
/// @param window A window with a renderer; its deferred tasks run and it is laid out first.
/// @param scale Pixels per window unit (1 to 4 in quarters for the rendering check; see scaledSize for the size).
/// @param presented true for the frame as shown now, a morph in flight included; false for the settled app (as
/// Window::saveScreenshot's own @p presented, so that the two compare like with like).
/// @return Tightly packed 8-bit RGB, top row first; empty for a headless window or a scale that isn't finite and
/// above 0.
[[nodiscard]] std::vector<std::uint8_t> drawFromScratch(Window& window, float scale, bool presented = false);

/// Draws a window's frame offscreen at a scale: the pixels Window::saveScreenshot(path, scale) writes, with its
/// deferred tasks run, laid out, and its damage cleared, as that does; nothing is written.
/// @param window A window with a renderer.
/// @param scale Pixels per window unit (see scaledSize for the size).
/// @return Tightly packed 8-bit RGB, top row first; empty for a headless window or a scale that isn't finite and
/// above 0.
[[nodiscard]] std::vector<std::uint8_t> drawOffscreen(Window& window, float scale);

/// Window::showListening() for a window that is on no screen, which that refuses: for tests of how the mark is drawn.
/// No microphone may be turned on under it.
/// @param window The window.
/// @param mark The mark.
/// @return Its id for Window::hideListening(), or 0 as there.
std::uint64_t showListeningOffScreen(Window& window, ListeningMark mark);

/// Does what Window::render() does, but doesn't present the frame: timers, deferred tasks, layout, and drawing
/// into the window's canvas (copied to its back buffer). What a frame costs the library, without the windowing
/// system's own cost of showing it (benchmarks).
/// @param window The window; a headless one lays out instead.
void renderWithoutPresenting(Window& window);

/// The draw calls a window's renderer made for the last frame it drew, presented or not: unlike
/// Window::frameStatistics(), it counts a frame of renderWithoutPresenting() too (benchmarks).
/// @param window The window.
/// @return The count; 0 for a headless window.
[[nodiscard]] std::size_t lastDrawCalls(const Window& window);

/// What a window's renderer would be given for its next frame, and the damage handed over with it (the window
/// forgets it, as after a frame). For tests of retained geometry, which need no OpenGL.
/// @param window The window, laid out.
/// @return The frame.
[[nodiscard]] Frame takeFrame(Window& window);

} // namespace affresco::detail
