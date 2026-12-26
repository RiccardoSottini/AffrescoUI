/// @file
/// Tests that need a window: the microphone's mark (Window::showListening()) draws above a screen that covers the
/// whole window, no picture taken with the pick layer hidden shows it, and taking it away gives the frame back
/// exactly.
///
/// Built into affrescoui_window_tests: it draws in a hidden window.

#include "Headless.hpp" // drawOffscreen

#include <affresco/render/Application.hpp>
#include <affresco/render/Panel.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <cstdint>
#include <vector>

TEST_CASE("window: the microphone's mark is drawn above everything a screen draws, and in nobody else's picture") {
	affresco::Application app(affresco::ApplicationOptions{nullptr, true});
	affresco::Window& window = app.createWindow("listening", 320, 160);
	window.root().setColor(affresco::Color::hex(0xffffff));
	affresco::Panel& cover = window.root().add<affresco::Panel>(); // a screen that tries to hide it
	cover.setSize(affresco::pct(100.0f), affresco::pct(100.0f));
	cover.setColor(affresco::Color::hex(0x1e293b));
	cover.setOverlay("", affresco::Placement::Window);

	const std::vector<std::uint8_t> before = affresco::detail::drawOffscreen(window, 1.0f);
	REQUIRE_FALSE(before.empty());
	const std::uint64_t id = window.showListening({"Listening. Esc to cancel", [](affresco::ListeningEnd) {}});
	REQUIRE(id != 0);
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) != before);

	window.setPickLayerVisible(false); // an agent's picture
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) == before);
	window.setPickLayerVisible(true);
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) != before);

	window.hideListening(id);
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) == before);
}
