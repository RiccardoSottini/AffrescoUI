/// @file
/// detail::createHeadlessWindow: a Window without a platform window or a renderer.

#include "Headless.hpp"
#include "paint/Renderer.hpp"
#include "platform/Platform.hpp"

#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <utility>

namespace affresco::detail {

/// Reaches Window's private constructor, for windows not made by an Application.
struct WindowFactory {
	/// Creates a headless window.
	/// @param width Width in window units.
	/// @param height Height in window units.
	/// @param clock Its clock.
	/// @param title Its title.
	/// @return The window.
	static std::unique_ptr<Window> headless(int width, int height, const Clock& clock, std::string title) {
		return std::unique_ptr<Window>(new Window(nullptr, nullptr, clock, std::move(title), width, height));
	}

	/// Renders a frame, without presenting it.
	/// @param window The window.
	static void renderOnly(Window& window) {
		window.runTimers();
		window.runDeferred();
		if(!window.redrawDirty_) return;
		if(window.renderer_) window.draw();
		else window.updateLayout();
		window.redrawDirty_ = false;
	}

	/// The draw calls of a window's last frame.
	/// @param window The window.
	/// @return The count; 0 for a headless window.
	static std::size_t drawCalls(const Window& window) { return window.renderer_ ? window.renderer_->drawCalls() : 0; }

	/// A window's next frame, its damage handed over.
	/// @param window The window.
	/// @return The frame.
	static Frame take(Window& window) {
		window.updateLayout();
		Frame frame = window.frame();
		window.clearDamage();
		return frame;
	}

	/// Draws a window's frame from nothing.
	/// @param window The window.
	/// @param scale Pixels per window unit.
	/// @param presented Whether it shows the presentations and the ghosts (detail::Frame::presented).
	/// @return The pixels; empty for a headless window.
	static std::vector<std::uint8_t> fromScratch(Window& window, float scale, bool presented) {
		const std::optional<platform::PixelSize> size = scaledSize(window.width_, window.height_, scale);
		if(!window.renderer_ || !size) return {};
		window.runDeferred();
		window.native_->makeCurrent();
		window.updateLayout();
		window.refreshSnapshots();
		Frame frame = window.frame();
		frame.presented = presented;
		return window.renderer_->drawFromScratch(frame, *size);
	}

	/// Draws a window's frame offscreen, as Window::saveScreenshot(path, scale) does before writing it.
	/// @param window The window.
	/// @param scale Pixels per window unit.
	/// @return The pixels; empty for a headless window.
	static std::vector<std::uint8_t> offscreen(Window& window, float scale) {
		const std::optional<platform::PixelSize> size = scaledSize(window.width_, window.height_, scale);
		if(!window.renderer_ || !size) return {};
		window.runDeferred();
		window.native_->makeCurrent(); // the image is created in it
		window.updateLayout();
		window.refreshSnapshots();
		std::vector<std::uint8_t> pixels = window.renderer_->drawOffscreen(window.frame(), *size);
		window.clearDamage();
		return pixels;
	}

	/// Puts the microphone's mark up in a window that is on no screen.
	/// @param window The window.
	/// @param mark The mark.
	/// @return Its id, or 0.
	static std::uint64_t listening(Window& window, ListeningMark mark) { return window.putListening(std::move(mark)); }
};

std::unique_ptr<Window> createHeadlessWindow(int width, int height, const Clock& clock, std::string title) {
	return WindowFactory::headless(width, height, clock, std::move(title));
}

std::optional<platform::PixelSize> scaledSize(int width, int height, float scale) noexcept {
	if(!std::isfinite(scale) || scale <= 0.0f) return std::nullopt;
	// In double, so a whole-number scale gives exactly width * scale, as it did when the scale was an int
	const double pixelsWide = std::round(static_cast<double>(width) * static_cast<double>(scale));
	const double pixelsHigh = std::round(static_cast<double>(height) * static_cast<double>(scale));
	constexpr double largest = static_cast<double>(std::numeric_limits<int>::max());
	if(pixelsWide > largest || pixelsHigh > largest) return std::nullopt;
	return platform::PixelSize{static_cast<int>(pixelsWide), static_cast<int>(pixelsHigh)};
}

std::vector<std::uint8_t> drawFromScratch(Window& window, float scale, bool presented) {
	return WindowFactory::fromScratch(window, scale, presented);
}

std::vector<std::uint8_t> drawOffscreen(Window& window, float scale) { return WindowFactory::offscreen(window, scale); }

std::uint64_t showListeningOffScreen(Window& window, ListeningMark mark) {
	return WindowFactory::listening(window, std::move(mark));
}

Frame takeFrame(Window& window) { return WindowFactory::take(window); }

void renderWithoutPresenting(Window& window) { WindowFactory::renderOnly(window); }

std::size_t lastDrawCalls(const Window& window) { return WindowFactory::drawCalls(window); }

} // namespace affresco::detail
