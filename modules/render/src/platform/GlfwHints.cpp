/// @file
/// The GLFW platform's hints for the windows it creates (their context, scale, graphics API, border, layer, place and
/// focus), the unit scale they start with, their icon's pixels, and the display a window is on.

#include "platform/GlfwHints.hpp"

#include "platform/UnitScale.hpp"

#include "affresco/render/Bitmap.hpp"
#include "affresco/render/Window.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace affresco::platform {

/// Asks GLFW for the context of this build's backend, with a stencil and no depth buffer (and no alpha in a page's
/// canvas), in the windows created next.
void hintContext() {
#ifdef AFFRESCOUI_GLES3
	// OpenGL ES 3.0 through EGL: ANGLE (macOS, Windows), Mesa (Linux)
	glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_ES_API);
	glfwWindowHint(GLFW_CONTEXT_CREATION_API, GLFW_EGL_CONTEXT_API);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
#else
	// OpenGL 4.1 core: the highest version available on macOS
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#endif
	// A stencil for transformed clips (gl/Stencil.cpp) and no depth: nothing tests depth in a window's framebuffer
	// (a GpuSurface that does has its own), so the driver needn't keep a depth buffer the window's size
	glfwWindowHint(GLFW_DEPTH_BITS, 0);
	glfwWindowHint(GLFW_STENCIL_BITS, 8);
#ifdef __EMSCRIPTEN__
	// No alpha in a page's canvas: soft edges and letters leave less than a full one behind, which a desktop's window
	// ignores, but through which a page shows its own background
	glfwWindowHint(GLFW_ALPHA_BITS, 0);
#endif
}

/// Whether the windowing system's coordinates are pixels, whatever the display's scale (Win32, X11): there a
/// window unit is unitScale() pixels, converted at the edge by GlfwWindow. Elsewhere (Cocoa, Wayland, the web, the
/// null platform of headless runs) GLFW already speaks in units and scales the framebuffer itself.
/// @return true on Win32 and X11.
bool unitsArePixels() {
#ifdef __EMSCRIPTEN__
	return false;
#else
	return glfwGetPlatform() == GLFW_PLATFORM_WIN32 || glfwGetPlatform() == GLFW_PLATFORM_X11;
#endif
}

/// The unit scale a new window starts with: the primary display's, where it opens (GlfwWindow corrects it if
/// the window lands on another display).
/// @param scalesUnits Whether window units are scaled here (unitsArePixels()).
/// @return Pixels per window unit; exactly 1 where units aren't scaled.
float startingUnitScale(bool scalesUnits) {
	if(!scalesUnits) return 1.0f;
	GLFWmonitor* primary = glfwGetPrimaryMonitor();
	if(!primary) return 1.0f;
	float x = 1.0f, y = 1.0f;
	glfwGetMonitorContentScale(primary, &x, &y);
	return unitScale(x);
}

/// Leaves the scaling of the windows created next to GlfwWindow: GLFW_SCALE_TO_MONITOR stays off (its default,
/// said here so no earlier hint changes it), as GlfwWindow sizes Win32 and X11 windows by the rounded unit scale
/// itself and keeps them in units when the scale changes. GLFW_SCALE_FRAMEBUFFER keeps its default (on), which gives
/// Cocoa and Wayland windows their framebuffer at the display's scale.
void hintScale() { glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_FALSE); }

/// Tells GLFW, before it starts, which of the system's graphics APIs ANGLE draws with: Metal on macOS,
/// Direct3D 11 on Windows. Other EGLs (Mesa's) ignore it, and the gl41 backend doesn't use EGL.
void hintAngle() {
#if defined(AFFRESCOUI_GLES3) && defined(__APPLE__)
	glfwInitHint(GLFW_ANGLE_PLATFORM_TYPE, GLFW_ANGLE_PLATFORM_TYPE_METAL);
#elif defined(AFFRESCOUI_GLES3) && defined(_WIN32)
	glfwInitHint(GLFW_ANGLE_PLATFORM_TYPE, GLFW_ANGLE_PLATFORM_TYPE_D3D11);
#endif
}

/// Whether the windowing system places windows on a shared desktop and keeps one above the others: not on Wayland,
/// whose windows have no global position and no always-on-top (GLFW reports an error for either), nor on the web,
/// where a window is a canvas in a page.
/// @return true on Cocoa, Win32 and X11.
bool placesWindows() {
#ifdef __EMSCRIPTEN__
	return false;
#else
	return glfwGetPlatform() != GLFW_PLATFORM_WAYLAND;
#endif
}

/// Asks GLFW for a window's border, layer, place and focus (WindowOptions) in the window created next; undo it with
/// hintOrdinaryWindow() once it is created. GLFW can't read a hint back, so the ordinary values are what is put back.
/// @param options The options.
/// @param hidden Whether windows open hidden: they never take the focus, whatever the options say.
/// @param scale Pixels per window unit where the windowing system's coordinates are pixels (startingUnitScale()).
void hintOptions(const WindowOptions& options, bool hidden, float scale) {
	glfwWindowHint(GLFW_DECORATED, options.decorated ? GLFW_TRUE : GLFW_FALSE);
	const bool focuses = options.focusOnShow && !hidden;
	glfwWindowHint(GLFW_FOCUSED, focuses ? GLFW_TRUE : GLFW_FALSE);
	glfwWindowHint(GLFW_FOCUS_ON_SHOW, focuses ? GLFW_TRUE : GLFW_FALSE);
	if(!placesWindows()) return; // the window opens plain where it can't be placed or kept on top
	glfwWindowHint(GLFW_FLOATING, options.floating ? GLFW_TRUE : GLFW_FALSE);
	if(!options.position) return;
	glfwWindowHint(GLFW_POSITION_X, unitsToCoordinate(options.position->x, scale));
	glfwWindowHint(GLFW_POSITION_Y, unitsToCoordinate(options.position->y, scale));
}

/// Puts back the hints hintOptions() sets, as an ordinary window has them (GLFW's defaults), so they reach no later
/// window. The other hints (the context, GLFW_VISIBLE that tests set) are left as they are.
/// @param hidden Whether windows open hidden: their focus hints stay off, as GlfwPlatform's hidden windows have them.
void hintOrdinaryWindow(bool hidden) {
	glfwWindowHint(GLFW_DECORATED, GLFW_TRUE);
	glfwWindowHint(GLFW_FOCUSED, hidden ? GLFW_FALSE : GLFW_TRUE);
	glfwWindowHint(GLFW_FOCUS_ON_SHOW, hidden ? GLFW_FALSE : GLFW_TRUE);
	glfwWindowHint(GLFW_FLOATING, GLFW_FALSE);
	glfwWindowHint(GLFW_POSITION_X, static_cast<int>(GLFW_ANY_POSITION));
	glfwWindowHint(GLFW_POSITION_Y, static_cast<int>(GLFW_ANY_POSITION));
}

#ifndef __EMSCRIPTEN__
/// A window icon's pixels as GLFW takes them: RGBA, not premultiplied, at most 256 pixels a side (each pixel
/// the average of a square of the image's), so the X11 property stays small whatever the image.
/// @param icon The image.
/// @param pixels Receives the pixels; the result points into them.
/// @return The image for glfwSetWindowIcon().
GLFWimage iconImage(const Bitmap& icon, std::vector<std::uint8_t>& pixels) {
	constexpr int largest = 256;
	const int step = (std::max(icon.width(), icon.height()) + largest - 1) / largest; // the square's side
	const int width = std::max(1, icon.width() / step), height = std::max(1, icon.height() / step);
	const std::span<const std::uint8_t> source = icon.pixels();
	const auto offset = [](int x, int y, int rowWidth) {
		return (static_cast<std::size_t>(y) * static_cast<std::size_t>(rowWidth) + static_cast<std::size_t>(x)) * 4;
	};
	pixels.assign(offset(0, height, width), 0);
	for(int y = 0; y < height; ++y)
		for(int x = 0; x < width; ++x) {
			std::array<unsigned, 4> sum{};
			unsigned count = 0;
			for(int sy = y * step; sy < std::min((y + 1) * step, icon.height()); ++sy)
				for(int sx = x * step; sx < std::min((x + 1) * step, icon.width()); ++sx, ++count)
					for(std::size_t c = 0; c < 4; ++c) sum[c] += source[offset(sx, sy, icon.width()) + c];
			std::uint8_t* out = &pixels[offset(x, y, width)];
			const unsigned alpha = sum[3] / count;
			out[3] = static_cast<std::uint8_t>(alpha);
			for(std::size_t c = 0; c < 3 && alpha > 0; ++c) // the Bitmap's colours are premultiplied, GLFW's aren't
				out[c] = static_cast<std::uint8_t>(std::min(255u, (sum[c] / count * 255 + alpha / 2) / alpha));
		}
	return {width, height, pixels.data()};
}
#endif

GLFWmonitor* displayOf(GLFWwindow* window) {
	int x = 0, y = 0, width = 0, height = 0;
	glfwGetWindowPos(window, &x, &y);
	glfwGetWindowSize(window, &width, &height);
	int count = 0;
	GLFWmonitor* const* monitors = glfwGetMonitors(&count);
	GLFWmonitor* best = glfwGetPrimaryMonitor();
	long long most = 0;
	for(int i = 0; i < count; ++i) {
		int mx = 0, my = 0;
		glfwGetMonitorPos(monitors[i], &mx, &my);
		const GLFWvidmode* mode = glfwGetVideoMode(monitors[i]);
		if(!mode) continue;
		const long long across = std::max(0, std::min(x + width, mx + mode->width) - std::max(x, mx));
		const long long down = std::max(0, std::min(y + height, my + mode->height) - std::max(y, my));
		if(across * down > most) {
			most = across * down;
			best = monitors[i];
		}
	}
	return best;
}

} // namespace affresco::platform
