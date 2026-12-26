/// @file
/// Tests that need a window: the microphone's mark (Window::showListening()) draws above a screen that covers the
/// whole window, in a window of the smallest size a person may make too, no picture taken with the pick layer hidden
/// shows it, and taking it away gives the frame back exactly.
///
/// Built into affrescoui_window_tests: it draws in a hidden window.

#include "Headless.hpp" // drawOffscreen, showListeningOffScreen

#include <affresco/render/Application.hpp>
#include <affresco/render/Panel.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <cstddef>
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
	// A window of a hidden run is on no screen, so nobody would see the mark: it is refused, and the microphone with it
	CHECK(window.showListening({"Listening", nullptr}) == 0);
	const std::uint64_t id =
	    affresco::detail::showListeningOffScreen(window, {"Listening. Esc to cancel", [](affresco::ListeningEnd) {}});
	REQUIRE(id != 0);
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) != before);

	window.setPickLayerVisible(false); // an agent's picture
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) == before);
	window.setPickLayerVisible(true);
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) != before);

	window.hideListening(id);
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) == before);

	window.setSize(48, 32); // the text has no room: the red dot is there still
	const std::vector<std::uint8_t> small = affresco::detail::drawOffscreen(window, 1.0f);
	REQUIRE(affresco::detail::showListeningOffScreen(window,
	                                                 {"Listening. Esc to cancel", [](affresco::ListeningEnd) {}}) != 0);
	const std::vector<std::uint8_t> marked = affresco::detail::drawOffscreen(window, 1.0f);
	CHECK(marked != small);
	int red = 0;
	for(std::size_t at = 0; at + 2 < marked.size(); at += 3)
		if(marked[at] > 200 && marked[at + 1] < 100 && marked[at + 2] < 100) ++red;
	CHECK(red > 40); // a dot 10 wide
}
