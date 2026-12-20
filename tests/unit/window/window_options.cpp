/// @file
/// WindowOptions and placement on the platform's windows: a second window opens borderless, kept on top and where it
/// was asked for; its hints reach no later window; Window::setPosition() and Window::setFloating() after it opens;
/// the room on its display (Window::workArea()); and the close the person asks for, which a listener may refuse.
/// Hidden windows, never shown. Where the system has no global positions and no always-on-top (Wayland), the checks
/// that need them are skipped, saying so.

#include <affresco/affresco.hpp>

#include <GLFW/glfw3.h>
#include <doctest/doctest.h>

#include <cmath>
#include <optional>

using affresco::Application;
using affresco::CloseRequest;
using affresco::Vec2;
using affresco::Window;
using affresco::WindowOptions;

namespace {

/// Whether the windowing system places windows and keeps one on top: not Wayland.
/// @return true where it does.
bool placesWindows() {
	if(glfwGetPlatform() != GLFW_PLATFORM_WAYLAND) return true;
	MESSAGE("Wayland: no global positions and no always-on-top, skipped");
	return false;
}

/// Whether two places are the same, to within half a unit (a pixel's rounding at a fractional scale).
/// @param a One.
/// @param b The other.
/// @return true if they are.
bool near(Vec2 a, Vec2 b) { return std::abs(a.x - b.x) <= 0.5f && std::abs(a.y - b.y) <= 0.5f; }

/// A GLFW attribute of a window.
/// @param window The window.
/// @param attribute The attribute (GLFW_DECORATED, ...).
/// @return Its value.
int attribute(const Window& window, int attribute) { return glfwGetWindowAttrib(window.nativeHandle(), attribute); }

} // namespace

TEST_CASE("window options: borderless, kept on top and placed, without taking the focus") {
	Application app({nullptr, true});
	const Window& main = app.createWindow("main", 200, 120);
	WindowOptions options;
	options.decorated = false;
	options.floating = true;
	options.position = Vec2{140.0f, 160.0f};
	options.focusOnShow = false;
	const Window& part = app.createWindow("part", 160, 90, main, options);
	REQUIRE(part.nativeHandle() != nullptr);

	CHECK(attribute(part, GLFW_DECORATED) == GLFW_FALSE);
	CHECK(attribute(part, GLFW_FOCUS_ON_SHOW) == GLFW_FALSE);
	CHECK(attribute(part, GLFW_VISIBLE) == GLFW_FALSE); // the hidden hint survives the options
	if(placesWindows()) {
		CHECK(attribute(part, GLFW_FLOATING) == GLFW_TRUE);
		CHECK(part.isFloating());
		CHECK(near(part.position(), {140.0f, 160.0f}));
	} else {
		CHECK_FALSE(part.isFloating());
	}
}

TEST_CASE("window options: their hints reach no later window") {
	Application app({nullptr, true});
	const Window& main = app.createWindow("main", 200, 120);
	WindowOptions options;
	options.decorated = false;
	options.floating = true;
	options.position = Vec2{40.0f, 60.0f};
	static_cast<void>(app.createWindow("part", 160, 90, main, options));

	const Window& next = app.createWindow("next", 160, 90, main);
	CHECK(attribute(next, GLFW_DECORATED) == GLFW_TRUE);
	CHECK(attribute(next, GLFW_FLOATING) == GLFW_FALSE);
	CHECK(attribute(next, GLFW_VISIBLE) == GLFW_FALSE);
	CHECK_FALSE(next.isFloating());
	const Window& plain = app.createWindow("plain", 160, 90);
	CHECK(attribute(plain, GLFW_DECORATED) == GLFW_TRUE);
	CHECK(attribute(plain, GLFW_FLOATING) == GLFW_FALSE);
}

TEST_CASE("placement: a window moves and goes on top after it opens") {
	Application app({nullptr, true});
	Window& window = app.createWindow("main", 200, 120);
	if(!placesWindows()) {
		window.setPosition({60.0f, 80.0f}); // does nothing, and reports no error
		window.setFloating(true);
		CHECK_FALSE(window.isFloating());
		return;
	}
	window.setPosition({60.0f, 80.0f});
	CHECK(near(window.position(), {60.0f, 80.0f}));
	window.setFloating(true);
	CHECK(window.isFloating());
	CHECK(attribute(window, GLFW_FLOATING) == GLFW_TRUE);
	window.setFloating(false);
	CHECK_FALSE(window.isFloating());
}

TEST_CASE("placement: a window tells the room on its display") {
	Application app({nullptr, true});
	const Window& window = app.createWindow("main", 200, 120);
	const std::optional<Vec2> area = window.workArea();
	if(!area) {
		MESSAGE("No display to ask, skipped");
		return;
	}
	CHECK(area->x > 0.0f);
	CHECK(area->y > 0.0f);
}

TEST_CASE("close request: the system's close is refused by a listener that keeps the window open, else it closes") {
	Application app({nullptr, true});
	Window& window = app.createWindow("main", 200, 120);
	GLFWwindow* handle = window.nativeHandle();
	// What GLFW does when the person closes the window: marks it to close, then calls the close callback
	const GLFWwindowclosefun closed = glfwSetWindowCloseCallback(handle, nullptr);
	glfwSetWindowCloseCallback(handle, closed);
	REQUIRE(closed != nullptr);
	const auto close = [&] {
		glfwSetWindowShouldClose(handle, GLFW_TRUE);
		closed(handle);
	};

	close(); // with no listener, it closes
	CHECK(window.shouldClose());
	window.setShouldClose(false);

	bool keep = true;
	window.onCloseRequested.connect([&keep](CloseRequest& request) { request.keepOpen = keep; });
	close();
	CHECK_FALSE(window.shouldClose());
	CHECK(glfwWindowShouldClose(handle) == GLFW_FALSE);
	keep = false;
	close();
	CHECK(window.shouldClose());
}
