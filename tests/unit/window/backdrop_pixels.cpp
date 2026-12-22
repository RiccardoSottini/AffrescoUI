/// @file
/// Tests that need a window: backdrops (Panel::setBackdrop()) in pixels. A frame drawn only where it changed draws
/// the pixels a frame drawn from scratch does, for several looks, at scales 1 and 2: over a child that changes,
/// turned and scaled, and in a cached subtree, which draws the part's colour alone; and the blur shows: a stripe's
/// sharp edge under a translucent part comes out soft.

#include "Headless.hpp"

#include <affresco/affresco.hpp>

#include <GLFW/glfw3.h>
#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

/// Stripes of colour under the translucent part, so it has something to blur.
/// @param parent Where they go.
/// @return The stripes, left to right.
std::array<affresco::Panel*, 6> addStripes(affresco::Panel& parent) {
	constexpr std::array<std::uint32_t, 6> colors{0xef4444, 0xf59e0b, 0x10b981, 0x3b82f6, 0x8b5cf6, 0x0f172a};
	std::array<affresco::Panel*, 6> stripes{};
	for(std::size_t i = 0; i < stripes.size(); ++i) {
		affresco::Panel& stripe = parent.add<affresco::Panel>();
		stripe.setPosition(affresco::px(20.0f + 40.0f * static_cast<float>(i)), affresco::px(10.0f));
		stripe.setSize(affresco::px(30.0f), affresco::px(180.0f));
		stripe.setColor(affresco::Color::hex(colors.at(i)));
		stripes.at(i) = &stripe;
	}
	return stripes;
}

/// A translucent part's look: its colour and its backdrop.
struct Look {
	affresco::Color color{};       ///< The part's colour.
	affresco::Backdrop backdrop{}; ///< What it does to what is behind.
};

/// The looks every test draws: frosted, a strong blur that greys what is behind, a light blur under an opaque colour.
constexpr std::array<Look, 3> looks{{
    {affresco::Color{0.86f, 0.92f, 1.0f, 0.35f}, {12.0f, 1.4f}},
    {affresco::Color{0.06f, 0.09f, 0.16f, 0.6f}, {36.0f, 0.2f}},
    {affresco::Color{1.0f, 1.0f, 1.0f, 1.0f}, {4.0f, 1.0f}},
}};

/// Opens a hidden window on a light ground.
/// @param app The application.
/// @return The window.
affresco::Window* openWindow(affresco::Application& app) {
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	affresco::Window& window = app.createWindow("backdrops", 300, 200);
	window.root().setColor(affresco::Color::hex(0xf8fafc));
	return &window;
}

/// Adds the translucent panel.
/// @param parent Where it goes.
/// @param look Its look.
/// @return The panel.
affresco::Panel* addTranslucent(affresco::Panel& parent, const Look& look) {
	affresco::Panel& panel = parent.add<affresco::Panel>();
	panel.setPosition(affresco::px(60.0f), affresco::px(50.0f));
	panel.setSize(affresco::px(150.0f), affresco::px(90.0f));
	panel.setCornerRadii(affresco::CornerRadii::all(14.0f));
	panel.setColor(look.color);
	panel.setBackdrop(look.backdrop);
	return &panel;
}

/// A window of stripes with a translucent panel over them.
struct Scene {
	affresco::Window* window = nullptr;        ///< The window, owned by the application.
	std::array<affresco::Panel*, 6> stripes{}; ///< The stripes.
	affresco::Panel* part = nullptr;           ///< The translucent panel.

	/// Opens it.
	/// @param app The application.
	/// @param look The part's look.
	Scene(affresco::Application& app, const Look& look)
	    : window(openWindow(app)), stripes(addStripes(window->root())), part(addTranslucent(window->root(), look)) {}
};

/// Draws a window's frame as its pictures do (retained, where it changed) and from scratch, at a scale, and
/// requires the two to be the same pixels.
/// @param window The window.
/// @param scale Pixels per window unit.
void requireSame(affresco::Window& window, float scale) {
	CAPTURE(scale);
	const std::vector<std::uint8_t> drawn = affresco::detail::drawOffscreen(window, scale);
	const std::vector<std::uint8_t> fresh = affresco::detail::drawFromScratch(window, scale);
	REQUIRE_FALSE(drawn.empty());
	CHECK(drawn.size() == fresh.size());
	std::size_t different = 0;
	for(std::size_t i = 0; i < drawn.size() && i < fresh.size(); ++i)
		if(drawn[i] != fresh[i]) ++different;
	CHECK(different == 0u);
}

/// The RGB of a pixel of a picture.
/// @param pixels The picture: tightly packed RGB, top row first.
/// @param width Its width, in pixels.
/// @param x The pixel's column.
/// @param y The pixel's row.
/// @return Its red, green and blue.
std::array<int, 3> pixelAt(const std::vector<std::uint8_t>& pixels, int width, int x, int y) {
	const auto at = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 3u;
	return {pixels.at(at), pixels.at(at + 1u), pixels.at(at + 2u)};
}

} // namespace

TEST_CASE("backdrop: frames drawn where they changed equal frames drawn from scratch, for each look") {
	affresco::Application app;
	for(std::size_t index = 0; index < looks.size(); ++index) {
		CAPTURE(index);
		Scene scene(app, looks.at(index));
		for(const float scale : {1.0f, 2.0f}) {
			requireSame(*scene.window, scale);                          // whole
			scene.stripes[5]->setColor(affresco::Color::hex(0x22d3ee)); // beside it
			requireSame(*scene.window, scale);
			scene.stripes[2]->setColor(affresco::Color::hex(scale > 1.5f ? 0x111827 : 0xfde047)); // under it
			requireSame(*scene.window, scale);
		}
	}
}

TEST_CASE("backdrop: over a child that changes, turned and scaled") {
	affresco::Application app;
	Scene scene(app, looks.front());
	requireSame(*scene.window, 1.0f);
	for(int frame = 0; frame < 4; ++frame) { // a child under it moves
		scene.stripes[3]->setPosition(affresco::px(140.0f + 9.0f * static_cast<float>(frame)), affresco::px(10.0f));
		requireSame(*scene.window, 1.0f);
	}
	scene.part->setTransform(affresco::Affine2::compose({4.0f, -3.0f}, 12.0f, {1.15f, 0.9f}, {0.0f, 0.0f}));
	requireSame(*scene.window, 1.0f);
	requireSame(*scene.window, 2.0f);
	scene.stripes[1]->setColor(affresco::Color::hex(0x6366f1));
	requireSame(*scene.window, 2.0f);

	scene.window->render();
	CHECK(scene.window->frameStatistics().backdropPasses == 1u);
	CHECK(scene.window->frameStatistics().backdropFallbacks == 0u);
}

TEST_CASE("backdrop: the blur shows, a sharp edge behind comes out soft") {
	affresco::Application app;
	const Look clear{affresco::Color{1.0f, 1.0f, 1.0f, 0.2f}, {}};
	const Look frosted{clear.color, {16.0f, 1.0f}};
	const Scene plain(app, clear);
	const Scene blurred(app, frosted);
	const std::vector<std::uint8_t> sharp = affresco::detail::drawFromScratch(*plain.window, 1.0f);
	const std::vector<std::uint8_t> soft = affresco::detail::drawFromScratch(*blurred.window, 1.0f);
	// The light gap between the green and the blue stripes (x 130 to 140), under the part (x 60 to 210)
	const std::array<int, 3> gapSharp = pixelAt(sharp, 300, 135, 95);
	const std::array<int, 3> gapSoft = pixelAt(soft, 300, 135, 95);
	int apart = 0;
	for(std::size_t channel = 0; channel < 3; ++channel) apart += std::abs(gapSharp.at(channel) - gapSoft.at(channel));
	CHECK(apart > 30); // the stripes' colours bleed into the light gap between them
	const std::array<int, 3> outside = pixelAt(soft, 300, 30, 30); // a stripe away from the part: as it was
	CHECK(outside == pixelAt(sharp, 300, 30, 30));
}

TEST_CASE("backdrop: in a cached subtree the colour draws alone") {
	affresco::Application app;
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	affresco::Window& window = app.createWindow("cached backdrop", 300, 200);
	window.root().setColor(affresco::Color::hex(0xffffff));
	affresco::Panel& cached = window.root().add<affresco::Panel>();
	cached.setPosition(affresco::px(40.0f), affresco::px(40.0f));
	cached.setSize(affresco::px(200.0f), affresco::px(120.0f));
	cached.setColor(affresco::Color::hex(0xffffff));
	cached.setCached(true);
	affresco::Panel& part = cached.add<affresco::Panel>();
	part.setPosition(affresco::px(20.0f), affresco::px(20.0f));
	part.setSize(affresco::px(120.0f), affresco::px(70.0f));
	part.setColor(affresco::Color::hex(0x2563eb).withAlpha(0.5f));
	part.setBackdrop(affresco::Backdrop{.blur = 12.0f, .saturation = 1.4f});

	window.render();
	CHECK(window.frameStatistics().backdropPasses == 0u);
	CHECK(window.frameStatistics().backdropFallbacks == 1u);
	requireSame(window, 1.0f);
	const std::vector<std::uint8_t> pixels = affresco::detail::drawFromScratch(window, 1.0f);
	const std::array<int, 3> middle = pixelAt(pixels, 300, 120, 95); // half the colour over white
	CHECK(std::abs(middle[0] - (0x25 + 0xff) / 2) <= 2);
	CHECK(std::abs(middle[1] - (0x63 + 0xff) / 2) <= 2);
	CHECK(std::abs(middle[2] - (0xeb + 0xff) / 2) <= 2);
}
