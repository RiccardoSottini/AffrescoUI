/// @file
/// Tests that need a window: fingers on a drawn one (Window::routeTouch()). A tap leaves the frame as it was before
/// the finger came, with no hover drawn, and what the on-screen keyboard makes the content do is drawn where it
/// changed as in a frame drawn from scratch.

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/TextArea.hpp>
#include <affresco/render/Touch.hpp>

#include <GLFW/glfw3.h>
#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

/// Touches a point of a window and lifts.
/// @param window The window.
/// @param at The point, in window units.
void tap(affresco::Window& window, affresco::Vec2 at) {
	const double now = window.clock().seconds();
	window.routeTouch({1, affresco::TouchPhase::Began, at, now});
	window.routeTouch({1, affresco::TouchPhase::Ended, at, now + 0.05});
}

/// Whether the frame drawn where it changed is the one drawn from scratch.
/// @param window The window.
/// @return true if they are the same pixels.
bool drawnWhole(affresco::Window& window) {
	const std::vector<std::uint8_t> drawn = affresco::detail::drawOffscreen(window, 1.0f);
	REQUIRE_FALSE(drawn.empty());
	return drawn == affresco::detail::drawFromScratch(window, 1.0f);
}

} // namespace

TEST_CASE("touch: a tap leaves no hover drawn") {
	affresco::Application app;
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	affresco::Window& window = app.createWindow("touch hover", 240, 160);
	window.root().setColor(affresco::Color::hex(0xffffff));
	affresco::Panel& button = window.root().add<affresco::Panel>();
	button.setPosition(affresco::px(20.0f), affresco::px(20.0f));
	button.setSize(affresco::px(80.0f), affresco::px(30.0f));
	button.setColor(affresco::Color::hex(0x2563eb));
	button.onHover.connect(
	    [&button](bool over) { button.setColor(affresco::Color::hex(over ? 0x111827u : 0x2563ebu)); });
	const std::vector<std::uint8_t> before = affresco::detail::drawOffscreen(window, 1.0f);

	tap(window, {60.0f, 35.0f});
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) == before);
	window.routeMouseMove({60.0f, 35.0f});
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) != before);
}

TEST_CASE("touch: the content that goes up for the on-screen keyboard is drawn whole, and comes back down") {
	affresco::Application app;
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	affresco::Window& window = app.createWindow("touch keyboard", 240, 160);
	window.root().setColor(affresco::Color::hex(0xf1f5f9));
	auto& field = window.root().add<affresco::TextArea>();
	field.setPosition(affresco::px(20.0f), affresco::px(120.0f));
	field.setSize(affresco::px(200.0f), affresco::px(30.0f));
	CHECK(drawnWhole(window));

	tap(window, {60.0f, 135.0f});
	window.setSafeArea({0.0f, 0.0f, 70.0f, 0.0f});
	window.render();
	CHECK(field.frame().bottom <= 90.0f);
	CHECK(drawnWhole(window));
	window.setSafeArea({});
	window.render();
	CHECK(field.frame().top == doctest::Approx(120.0f));
	CHECK(drawnWhole(window));
}
