/// @file
/// Tests that need a window: what glass costs a frame drawn where it changed (FrameStatistics). A change beside
/// glass draws as it would without the glass; a change under it draws the glass's box and what its blur reads
/// around it; past 8 glass parts a frame the rest draw their tint; with transparency reduced nothing is copied.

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

/// A window of stripes, hidden, with or without glass.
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

/// Adds a glass panel.
/// @param parent Where it goes.
/// @param area Where, in its parent's units.
/// @param blur Its blur.
/// @return The panel.
affresco::Panel& addGlass(affresco::Panel& parent, const affresco::Rect& area, float blur) {
	affresco::MaterialLook look;
	look.kind = affresco::MaterialKind::Glass;
	look.tint = affresco::Color::hex(0xffffff).withAlpha(0.3f);
	look.blur = blur;
	look.rim = 0.5f;
	affresco::Panel& glass = parent.add<affresco::Panel>();
	glass.setPosition(affresco::px(area.left), affresco::px(area.top));
	glass.setSize(affresco::px(area.width()), affresco::px(area.height()));
	glass.setCornerRadii(affresco::CornerRadii::all(10.0f));
	glass.setMaterial(look);
	return glass;
}

} // namespace

TEST_CASE("materials: a change beside glass draws as it would without the glass") {
	affresco::Application app;
	std::array<affresco::Panel*, 6> plainStripes{};
	std::array<affresco::Panel*, 6> glassStripes{};
	affresco::Window& plain = openStriped(app, "without glass", 400, 260, plainStripes);
	affresco::Window& glassy = openStriped(app, "with glass", 400, 260, glassStripes);
	addGlass(glassy.root(), {300.0f, 40.0f, 380.0f, 160.0f}, 8.0f); // reads 12 units around it: from 288
	plain.render();
	glassy.render();
	CHECK(glassy.frameStatistics().backdropPasses == 1u);

	plainStripes[0]->setColor(affresco::Color::hex(0x22d3ee));
	glassStripes[0]->setColor(affresco::Color::hex(0x22d3ee));
	plain.render();
	glassy.render();
	CHECK(glassy.frameStatistics().drawCalls == plain.frameStatistics().drawCalls);
	CHECK(glassy.frameStatistics().backdropPasses == 0u); // its reach wasn't drawn: the region didn't take it in
	CHECK(glassy.frameStatistics().backdropPixels == 0u);
	CHECK(glassy.frameStatistics().materialFallbacks == 0u);
}

TEST_CASE("materials: a change under glass draws the glass's box and its reach") {
	affresco::Application app;
	std::array<affresco::Panel*, 6> stripes{};
	affresco::Window& window = openStriped(app, "under glass", 400, 260, stripes);
	addGlass(window.root(), {60.0f, 50.0f, 210.0f, 140.0f}, 12.0f); // reads 18 units around it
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

TEST_CASE("materials: the ninth glass part draws its tint") {
	affresco::Application app;
	std::array<affresco::Panel*, 6> stripes{};
	affresco::Window& window = openStriped(app, "nine glass", 400, 260, stripes);
	for(int i = 0; i < 9; ++i) {
		const float left = 10.0f + 42.0f * static_cast<float>(i);
		addGlass(window.root(), {left, 200.0f, left + 36.0f, 240.0f}, 4.0f);
	}
	window.render();
	CHECK(window.frameStatistics().backdropPasses == 8u);
	CHECK(window.frameStatistics().materialFallbacks == 1u);
}

TEST_CASE("materials: with transparency reduced, glass copies nothing and draws its tint, opaque") {
	affresco::Application app;
	std::array<affresco::Panel*, 6> stripes{};
	affresco::Window& window = openStriped(app, "reduced", 400, 260, stripes);
	addGlass(window.root(), {60.0f, 50.0f, 210.0f, 140.0f}, 12.0f);
	window.render();
	CHECK(window.frameStatistics().backdropPasses == 1u);

	window.routeDisplay({window.contentScale(), window.colorScheme(), window.reducedMotion(), true});
	CHECK(window.reducedTransparency());
	window.render();
	CHECK(window.frameStatistics().backdropPasses == 0u);
	CHECK(window.frameStatistics().backdropPixels == 0u);
	CHECK(window.frameStatistics().materialFallbacks == 1u);
	const std::vector<std::uint8_t> pixels = affresco::detail::drawFromScratch(window, 1.0f);
	// Over a stripe, under the white tint, opaque: white
	const std::size_t middle = (std::size_t{95} * 400u + 135u) * 3u;
	REQUIRE(pixels.size() > middle + 2u);
	CHECK(pixels[middle] == 255);
	CHECK(pixels[middle + 1u] == 255);
	CHECK(pixels[middle + 2u] == 255);

	window.routeDisplay({window.contentScale(), window.colorScheme(), window.reducedMotion(), false});
	window.render();
	CHECK(window.frameStatistics().backdropPasses == 1u);
	CHECK(window.frameStatistics().materialFallbacks == 0u);
}
