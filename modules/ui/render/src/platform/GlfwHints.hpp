#pragma once

/// @file
/// The GLFW platform's hints for the windows it creates (their context, scale, graphics API, border, layer, place and
/// focus), the unit scale they start with, their icon's pixels, and the display a window is on; defined, with their
/// documentation, in platform/GlfwHints.cpp. Only platform/GlfwPlatform.cpp uses them.

#include <GLFW/glfw3.h>

#include <cstdint>
#include <vector>

namespace affresco {
class Bitmap;
struct WindowOptions;
} // namespace affresco

namespace affresco::platform {

/// Asks GLFW for the context of this build's backend, with a stencil and no depth buffer, in the windows created
/// next.
void hintContext();

/// Whether the windowing system's coordinates are pixels, whatever the display's scale (Win32, X11).
/// @return true on Win32 and X11.
bool unitsArePixels();

/// The unit scale a new window starts with: the primary display's, where it opens.
/// @param scalesUnits Whether window units are scaled here (unitsArePixels()).
/// @return Pixels per window unit; exactly 1 where units aren't scaled.
float startingUnitScale(bool scalesUnits);

/// Leaves the scaling of the windows created next to GlfwWindow (GLFW_SCALE_TO_MONITOR off).
void hintScale();

/// Tells GLFW, before it starts, which of the system's graphics APIs ANGLE draws with.
void hintAngle();

/// Whether the windowing system places windows on a shared desktop and keeps one above the others: not on Wayland
/// nor on the web.
bool placesWindows();

/// Asks GLFW for a window's border, layer, place and focus (WindowOptions) in the window created next.
void hintOptions(const WindowOptions& options, bool hidden, float scale);

/// Puts back the hints hintOptions() sets, as an ordinary window has them, so they reach no later window.
void hintOrdinaryWindow(bool hidden);

#ifndef __EMSCRIPTEN__
/// A window icon's pixels as GLFW takes them: RGBA, not premultiplied, at most 256 pixels a side.
/// @param icon The image.
/// @param pixels Receives the pixels; the result points into them.
/// @return The image for glfwSetWindowIcon().
GLFWimage iconImage(const Bitmap& icon, std::vector<std::uint8_t>& pixels);
#endif

/// The display that holds the most of a window, or the primary one. All in the windowing system's screen
/// coordinates (the window's size from GLFW as it is, like the displays'), so no window units here.
/// @param window The window.
/// @return The display, or nullptr if there is none.
GLFWmonitor* displayOf(GLFWwindow* window);

} // namespace affresco::platform
