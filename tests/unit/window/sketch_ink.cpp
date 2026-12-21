/// @file
/// Tests that need a window: ink shown with no drawing under way (Window::showInk()) draws over the frame, faint,
/// and hiding it gives back the frame exactly; ink that can't be read shows nothing. Pictures with the pick layer
/// hidden show a drawing's layer nowhere, and Morph::growFrom() changes no settled pixel.
///
/// Built into affrescoui_window_tests: it draws in a hidden window.

#include "Headless.hpp" // drawOffscreen, drawFromScratch

#include <affresco/render/Application.hpp>
#include <affresco/render/Input.hpp>
#include <affresco/render/Morph.hpp>
#include <affresco/render/Sketch.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

TEST_CASE("window: ink shown with no drawing draws, and hiding it gives the frame back exactly") {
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
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) != before);
	window.setPickLayerVisible(false); // shown ink is the caller's: it stays in a picture
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) != before);
	window.setPickLayerVisible(true);
	window.hideInk();
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) == before);
	window.showInk("not a path", affresco::Color::hex(0xf59e0b));
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) == before);
	window.hideInk();
	window.hideInk(); // twice: nothing
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) == before);
}

TEST_CASE("window: a drawing's layer shows in a frame, and in no picture taken with the pick layer hidden") {
	affresco::Application app(affresco::ApplicationOptions{nullptr, true});
	affresco::Window& window = app.createWindow("drawing", 240, 160);
	window.root().setColor(affresco::Color::hex(0xffffff));
	const std::vector<std::uint8_t> before = affresco::detail::drawOffscreen(window, 1.0f);
	affresco::SketchOptions options;
	options.hint = "Draw where it goes";
	REQUIRE(window.sketch(std::move(options), [](const std::optional<affresco::Sketch>&) {}) != 0);
	window.routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, affresco::Mods{}, {40.0f, 100.0f}});
	window.routeMouseMove({200.0f, 120.0f});
	window.routeMouseButton(
	    {affresco::MouseButton::Left, affresco::Action::Release, affresco::Mods{}, {200.0f, 120.0f}});
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) != before);
	window.setPickLayerVisible(false);
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) == before);
	window.setPickLayerVisible(true);
}

TEST_CASE("window: Morph::growFrom() changes no settled pixel") {
	affresco::Application app(affresco::ApplicationOptions{nullptr, true});
	affresco::Window& grown = app.createWindow("grown", 240, 160);
	affresco::Window& plain = app.createWindow("plain", 240, 160);
	for(affresco::Window* window : {&grown, &plain}) {
		window->root().setMorphKey(1);
		window->root().setColor(affresco::Color::hex(0xffffff));
		static_cast<void>(affresco::detail::drawOffscreen(*window, 1.0f));
	}
	grown.morph().setEnabled(true);
	grown.morph().capture(affresco::MorphCause::Revision);
	grown.morph().growFrom(affresco::Rect{180.0f, 100.0f, 220.0f, 140.0f});
	for(affresco::Window* window : {&grown, &plain}) {
		affresco::Panel& card = window->root().add<affresco::Panel>();
		card.setMorphKey(2);
		card.setPosition(affresco::px(20.0f), affresco::px(30.0f));
		card.setSize(affresco::px(120.0f), affresco::px(60.0f));
		card.setColor(affresco::Color::hex(0x1e293b));
	}
	grown.render(); // laid out: the morph is planned
	const std::vector<std::uint8_t> settled = affresco::detail::drawOffscreen(plain, 1.0f);
	REQUIRE(grown.morph().running());
	CHECK(affresco::detail::drawFromScratch(grown, 1.0f, true) != settled); // it is drawn at the area, first
	CHECK(affresco::detail::drawFromScratch(grown, 1.0f, false) == settled);
	grown.morph().settle();
	CHECK(affresco::detail::drawOffscreen(grown, 1.0f) == affresco::detail::drawOffscreen(plain, 1.0f));
}
