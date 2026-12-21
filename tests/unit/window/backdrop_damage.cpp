/// @file
/// Tests that need a window: what a backdrop costs a frame drawn where it changed (FrameStatistics). A change beside
/// a translucent part draws as it would without it; a change under it draws the part's box and what its blur reads
/// around it; past 8 blurred parts a frame the rest draw their colour; with transparency reduced nothing is copied.

#include "Headless.hpp"

#include <affresco/affresco.hpp>

#include <GLFW/glfw3.h>
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

/// A window of stripes, hidden, with or without a translucent part.
/// @param app The application.
/// @param title Its title.
/// @param width Its width, in window units.
/// @param height Its height, in window units.
/// @param stripes Where the stripes go, left to right.
/// @return The window.
affresco::Window& openStriped(affresco::Application& app, const char* title, int width, int height,
                              std::array<affresco::Panel*, 6>& stripes) {
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	affresco::Window& window = app.createWindow(title, width, height);
	window.root().setColor(affresco::Color::hex(0xf8fafc));
	constexpr std::array<std::uint32_t, 6> colors{0xef4444, 0xf59e0b, 0x10b981, 0x3b82f6, 0x8b5cf6, 0x0f172a};
	for(std::size_t i = 0; i < stripes.size(); ++i) {
		affresco::Panel& stripe = window.root().add<affresco::Panel>();
		stripe.setPosition(affresco::px(20.0f + 40.0f * static_cast<float>(i)), affresco::px(10.0f));
		stripe.setSize(affresco::px(30.0f), affresco::px(180.0f));
		stripe.setColor(affresco::Color::hex(colors.at(i)));
		stripes.at(i) = &stripe;
	}
	return window;
}

/// Adds a translucent panel: white at 30%, over a backdrop blur.
/// @param parent Where it goes.
/// @param area Where, in its parent's units.
/// @param blur Its blur.
/// @return The panel.
affresco::Panel& addTranslucent(affresco::Panel& parent, const affresco::Rect& area, float blur) {
	affresco::Panel& part = parent.add<affresco::Panel>();
	part.setPosition(affresco::px(area.left), affresco::px(area.top));
	part.setSize(affresco::px(area.width()), affresco::px(area.height()));
	part.setCornerRadii(affresco::CornerRadii::all(10.0f));
	part.setColor(affresco::Color::hex(0xffffff).withAlpha(0.3f));
	part.setBackdrop(affresco::Backdrop{.blur = blur});
	return part;
}

} // namespace

TEST_CASE("backdrop: a change beside a translucent part draws as it would without it") {
	affresco::Application app;
	std::array<affresco::Panel*, 6> plainStripes{};
	std::array<affresco::Panel*, 6> plainStripesToo{};
	affresco::Window& plain = openStriped(app, "without a backdrop", 400, 260, plainStripes);
	affresco::Window& translucent = openStriped(app, "with a backdrop", 400, 260, plainStripesToo);
	addTranslucent(translucent.root(), {300.0f, 40.0f, 380.0f, 160.0f}, 8.0f); // reads 12 units around it: from 288
	plain.render();
	translucent.render();
	CHECK(translucent.frameStatistics().backdropPasses == 1u);

	plainStripes[0]->setColor(affresco::Color::hex(0x22d3ee));
	plainStripesToo[0]->setColor(affresco::Color::hex(0x22d3ee));
	plain.render();
	translucent.render();
	CHECK(translucent.frameStatistics().drawCalls == plain.frameStatistics().drawCalls);
	CHECK(translucent.frameStatistics().backdropPasses == 0u); // its reach wasn't drawn: the region didn't take it in
	CHECK(translucent.frameStatistics().backdropPixels == 0u);
	CHECK(translucent.frameStatistics().backdropFallbacks == 0u);
}

TEST_CASE("backdrop: a change under a translucent part draws the part's box and its reach") {
	affresco::Application app;
	std::array<affresco::Panel*, 6> stripes{};
	affresco::Window& window = openStriped(app, "under a backdrop", 400, 260, stripes);
	addTranslucent(window.root(), {60.0f, 50.0f, 210.0f, 140.0f}, 12.0f); // reads 18 units around it
	window.render();
	const double scale = window.contentScale();
	const double least = std::floor(186.0 * scale) * std::floor(126.0 * scale);
	const double most = std::ceil(192.0 * scale) * std::ceil(132.0 * scale);
	CHECK(window.frameStatistics().backdropPasses == 1u);
	CHECK(static_cast<double>(window.frameStatistics().backdropPixels) >= least);

	stripes[2]->setColor(affresco::Color::hex(0x111827));
	window.render();
	CHECK(window.frameStatistics().backdropPasses == 1u);
	CHECK(static_cast<double>(window.frameStatistics().backdropPixels) >= least);
	CHECK(static_cast<double>(window.frameStatistics().backdropPixels) <= most);
}

TEST_CASE("backdrop: the ninth translucent part draws its colour") {
	affresco::Application app;
	std::array<affresco::Panel*, 6> stripes{};
	affresco::Window& window = openStriped(app, "nine backdrops", 400, 260, stripes);
	for(int i = 0; i < 9; ++i) {
		const float left = 10.0f + 42.0f * static_cast<float>(i);
		addTranslucent(window.root(), {left, 200.0f, left + 36.0f, 240.0f}, 4.0f);
	}
	window.render();
	CHECK(window.frameStatistics().backdropPasses == 8u);
	CHECK(window.frameStatistics().backdropFallbacks == 1u);
}

TEST_CASE("backdrop: with transparency reduced, nothing is copied and the colour draws opaque") {
	affresco::Application app;
	std::array<affresco::Panel*, 6> stripes{};
	affresco::Window& window = openStriped(app, "reduced", 400, 260, stripes);
	addTranslucent(window.root(), {60.0f, 50.0f, 210.0f, 140.0f}, 12.0f);
	window.render();
	CHECK(window.frameStatistics().backdropPasses == 1u);

	window.routeDisplay({window.contentScale(), window.colorScheme(), window.reducedMotion(), true});
	CHECK(window.reducedTransparency());
	window.render();
	CHECK(window.frameStatistics().backdropPasses == 0u);
	CHECK(window.frameStatistics().backdropPixels == 0u);
	CHECK(window.frameStatistics().backdropFallbacks == 1u);
	const std::vector<std::uint8_t> pixels = affresco::detail::drawFromScratch(window, 1.0f);
	// Over a stripe, under the white colour, opaque: white
	const std::size_t middle = (std::size_t{95} * 400u + 135u) * 3u;
	REQUIRE(pixels.size() > middle + 2u);
	CHECK(pixels[middle] == 255);
	CHECK(pixels[middle + 1u] == 255);
	CHECK(pixels[middle + 2u] == 255);

	window.routeDisplay({window.contentScale(), window.colorScheme(), window.reducedMotion(), false});
	window.render();
	CHECK(window.frameStatistics().backdropPasses == 1u);
	CHECK(window.frameStatistics().backdropFallbacks == 0u);
}
