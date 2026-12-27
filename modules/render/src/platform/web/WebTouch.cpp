/// @file
/// platform::WebTouch: what the program asks of the page (Touch.js), and what the page tells it.

#include "platform/web/WebTouch.hpp"

#include "affresco/render/Window.hpp"
#include "platform/web/WebAccessibility.hpp"

#include <emscripten.h>

#include <algorithm>
#include <cstdint>

// The page's side, in Touch.js; a window is the address the page hands back
extern "C" {
/// Starts listening for a window.
/// @param window It.
void affresco_touch_listen(void* window);
/// Stops listening for a window.
/// @param window It.
void affresco_touch_forget(void* window);
/// Shows the on-screen keyboard.
/// @param window The window that takes what it types.
/// @param entry What it types, a TextEntry.
void affresco_touch_show_keyboard(void* window, int entry);
/// Hides the on-screen keyboard.
/// @param window The window that took what it typed.
void affresco_touch_hide_keyboard(void* window);
}

namespace {

/// The window the page tells something.
/// @param window What it was given.
/// @return It.
affresco::Window& windowAt(void* window) { return *static_cast<affresco::Window*>(window); }

} // namespace

extern "C" {

/// A finger on the canvas did something.
/// @param window The window.
/// @param phase A TouchPhase.
/// @param id The finger.
/// @param x From the canvas's left, in CSS pixels, which are window units.
/// @param y From its top.
/// @param seconds When, by the page's clock.
EMSCRIPTEN_KEEPALIVE void affresco_touch_point(void* window, int phase, double id, double x, double y, double seconds) {
	windowAt(window).routeTouch({static_cast<std::int64_t>(id),
	                             static_cast<affresco::TouchPhase>(std::clamp(phase, 0, 3)),
	                             {static_cast<float>(x), static_cast<float>(y)},
	                             seconds});
}

/// The on-screen keyboard, or a real one while the page's field has the focus, pressed or let go of a key.
/// @param window The window.
/// @param key GLFW's code.
/// @param action GLFW's: 0 released, 1 pressed, 2 repeated.
/// @param mods GLFW's modifier bits.
EMSCRIPTEN_KEEPALIVE void affresco_touch_key(void* window, int key, int action, int mods) {
	windowAt(window).routeKey(
	    {static_cast<affresco::Key>(key), 0, static_cast<affresco::Action>(action), affresco::Mods{mods}});
}

/// A character was typed.
/// @param window The window.
/// @param codepoint It.
EMSCRIPTEN_KEEPALIVE void affresco_touch_char(void* window, int codepoint) {
	windowAt(window).routeChar({static_cast<char32_t>(codepoint)});
}

/// Text was pasted.
/// @param window The window.
/// @param text It, as UTF-8; the page's.
EMSCRIPTEN_KEEPALIVE void affresco_touch_paste(void* window, const char* text) { windowAt(window).routePaste(text); }

/// What covers the canvas's edges changed.
/// @param window The window.
/// @param top In CSS pixels, as the others.
/// @param right From the right.
/// @param bottom From the bottom, an on-screen keyboard included.
/// @param left From the left.
EMSCRIPTEN_KEEPALIVE void affresco_touch_safe_area(void* window, double top, double right, double bottom, double left) {
	windowAt(window).setSafeArea(
	    {static_cast<float>(top), static_cast<float>(right), static_cast<float>(bottom), static_cast<float>(left)});
}

/// The kind of device is known, or changed (a tablet got a mouse).
/// @param window The window.
/// @param kind A DeviceKind.
EMSCRIPTEN_KEEPALIVE void affresco_touch_device(void* window, int kind) {
	const auto device = static_cast<affresco::DeviceKind>(std::clamp(kind, 0, 2));
	windowAt(window).setDevice(device);
	windowAt(window).setPointerDevice(device == affresco::DeviceKind::Desktop ? affresco::InputDevice::Mouse
	                                                                          : affresco::InputDevice::Touch);
}

/// The person hid the on-screen keyboard.
/// @param window The window.
EMSCRIPTEN_KEEPALIVE void affresco_touch_keyboard_hidden(void* window) { windowAt(window).onScreenKeyboardHidden(); }

} // extern "C"

namespace affresco::platform {

WebTouch::WebTouch(Window& window) : window_(window) { affresco_touch_listen(&window_); }

WebTouch::~WebTouch() { affresco_touch_forget(&window_); }

void WebTouch::showKeyboard(TextEntry entry) {
	WebAccessibility* layer = WebAccessibility::of(window_);
	if(layer && layer->showField()) affresco_touch_hide_keyboard(&window_); // the field that gathers what is typed
	else affresco_touch_show_keyboard(&window_, static_cast<int>(entry));
}

void WebTouch::hideKeyboard() {
	if(WebAccessibility* layer = WebAccessibility::of(window_)) layer->hideField();
	affresco_touch_hide_keyboard(&window_);
}

} // namespace affresco::platform
