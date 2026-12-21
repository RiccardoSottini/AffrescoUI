/// @file
/// Tests that need a window: ink shown with no drawing under way (Window::showInk(), not built yet) changes no
/// pixel of the frame, and hiding it changes none either.
///
/// Built into affrescoui_window_tests: it draws in a hidden window.

#include "Headless.hpp" // drawOffscreen

#include <affresco/render/Application.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <cstdint>
#include <vector>

TEST_CASE("window: ink shown with no drawing changes no pixel of the frame") {
	affresco::Application app(affresco::ApplicationOptions{nullptr, true});
	affresco::Window& window = app.createWindow("ink", 240, 160);
	affresco::Panel& card = window.root().add<affresco::Panel>();
	card.setPosition(affresco::px(20.0f), affresco::px(30.0f));
	card.setSize(affresco::px(120.0f), affresco::px(60.0f));
	card.setColor(affresco::Color::hex(0x1e293b));

	const std::vector<std::uint8_t> before = affresco::detail::drawOffscreen(window, 1.0f);
	REQUIRE_FALSE(before.empty());
	window.showInk("M20 30L140 30L140 90L20 90Z", affresco::Color::hex(0xf59e0b));
	CHECK_FALSE(window.sketching());
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) == before);
	window.hideInk();
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) == before);
}
