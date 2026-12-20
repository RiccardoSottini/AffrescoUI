/// @file
/// Where a window is on the desktop, whether it stays on top, and the frame around a part cut out of an app
/// (Window::setPosition(), Window::setFloating(), Window::setFrame()). Declared ahead of their use: until a window
/// takes them, a window stays where the OS put it, in its own layer, with no frame.

#include "affresco/render/Window.hpp"

#include <optional>

namespace affresco {

// The bodies below are seams: each will read or change the window, so none is static

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): a seam, see above
Vec2 Window::position() const { return {}; }

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): a seam, see above
void Window::setPosition(Vec2 position) { static_cast<void>(position); }

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): a seam, see above
bool Window::isFloating() const { return false; }

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): a seam, see above
void Window::setFloating(bool floating) { static_cast<void>(floating); }

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): a seam, see above
void Window::setFrame(const std::optional<FrameOptions>& frame) { static_cast<void>(frame); }

} // namespace affresco
