/// @file
/// Tests that need a window: materials (Panel::setMaterial()) in pixels. A frame drawn only where it changed draws
/// the pixels a frame drawn from scratch does, for each kind, at scales 1 and 2: glass over a child that changes,
/// turned and scaled glass, and glass in a cached subtree, which draws its tint.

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

/// Stripes of colour under the material, so glass has something to blur.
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

/// A material with every value it draws set.
/// @param kind Its kind.
/// @return The material.
affresco::MaterialLook lookOf(affresco::MaterialKind kind) {
	affresco::MaterialLook look;
	look.kind = kind;
	look.tint = affresco::Color::hex(0xdbeafe).withAlpha(kind == affresco::MaterialKind::Glass ? 0.35f : 1.0f);
	look.blur = 12.0f;
	look.saturation = 1.4f;
	look.refraction = 0.5f;
	look.rim = 0.8f;
	look.grain = 0.1f;
	return look;
}

/// Opens a hidden window on a light ground.
/// @param app The application.
/// @return The window.
affresco::Window* openWindow(affresco::Application& app) {
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	affresco::Window& window = app.createWindow("materials", 300, 200);
	window.root().setColor(affresco::Color::hex(0xf8fafc));
	return &window;
}

/// Adds the panel of the material.
/// @param parent Where it goes.
/// @param look The material.
/// @return The panel.
affresco::Panel* addMaterial(affresco::Panel& parent, const affresco::MaterialLook& look) {
	affresco::Panel& panel = parent.add<affresco::Panel>();
	panel.setPosition(affresco::px(60.0f), affresco::px(50.0f));
	panel.setSize(affresco::px(150.0f), affresco::px(90.0f));
	panel.setCornerRadii(affresco::CornerRadii::all(14.0f));
	panel.setMaterial(look);
	return &panel;
}

/// A window of stripes with a material panel over them.
struct Scene {
	affresco::Window* window = nullptr;        ///< The window, owned by the application.
	std::array<affresco::Panel*, 6> stripes{}; ///< The stripes.
	affresco::Panel* material = nullptr;       ///< The panel of the material.

	/// Opens it.
	/// @param app The application.
	/// @param look The material.
	Scene(affresco::Application& app, const affresco::MaterialLook& look)
	    : window(openWindow(app)), stripes(addStripes(window->root())), material(addMaterial(window->root(), look)) {}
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

TEST_CASE("materials: frames drawn where they changed equal frames drawn from scratch, for each kind") {
	affresco::Application app;
	for(const affresco::MaterialKind kind : {affresco::MaterialKind::Glass, affresco::MaterialKind::Paper,
	                                         affresco::MaterialKind::Metal, affresco::MaterialKind::Matte}) {
		CAPTURE(static_cast<int>(kind));
		Scene scene(app, lookOf(kind));
		for(const float scale : {1.0f, 2.0f}) {
			requireSame(*scene.window, scale);                          // whole
			scene.stripes[5]->setColor(affresco::Color::hex(0x22d3ee)); // beside it
			requireSame(*scene.window, scale);
			scene.stripes[2]->setColor(affresco::Color::hex(scale > 1.5f ? 0x111827 : 0xfde047)); // under it
			requireSame(*scene.window, scale);
		}
	}
}

TEST_CASE("materials: glass over a child that changes, turned and scaled") {
	affresco::Application app;
	Scene scene(app, lookOf(affresco::MaterialKind::Glass));
	requireSame(*scene.window, 1.0f);
	for(int frame = 0; frame < 4; ++frame) { // a child under it moves
		scene.stripes[3]->setPosition(affresco::px(140.0f + 9.0f * static_cast<float>(frame)), affresco::px(10.0f));
		requireSame(*scene.window, 1.0f);
	}
	scene.material->setTransform(affresco::Affine2::compose({4.0f, -3.0f}, 12.0f, {1.15f, 0.9f}, {0.0f, 0.0f}));
	requireSame(*scene.window, 1.0f);
	requireSame(*scene.window, 2.0f);
	scene.stripes[1]->setColor(affresco::Color::hex(0x6366f1));
	requireSame(*scene.window, 2.0f);

	scene.window->render();
	CHECK(scene.window->frameStatistics().backdropPasses == 1u);
	CHECK(scene.window->frameStatistics().materialFallbacks == 0u);
}

TEST_CASE("materials: glass in a cached subtree draws its tint") {
	affresco::Application app;
	affresco::MaterialLook look = lookOf(affresco::MaterialKind::Glass);
	look.rim = 0.0f; // the tint alone, so the expected colour is exact
	look.tint = affresco::Color::hex(0x2563eb).withAlpha(0.5f);
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	affresco::Window& window = app.createWindow("cached glass", 300, 200);
	window.root().setColor(affresco::Color::hex(0xffffff));
	affresco::Panel& cached = window.root().add<affresco::Panel>();
	cached.setPosition(affresco::px(40.0f), affresco::px(40.0f));
	cached.setSize(affresco::px(200.0f), affresco::px(120.0f));
	cached.setColor(affresco::Color::hex(0xffffff));
	cached.setCached(true);
	affresco::Panel& glass = cached.add<affresco::Panel>();
	glass.setPosition(affresco::px(20.0f), affresco::px(20.0f));
	glass.setSize(affresco::px(120.0f), affresco::px(70.0f));
	glass.setMaterial(look);

	window.render();
	CHECK(window.frameStatistics().backdropPasses == 0u);
	CHECK(window.frameStatistics().materialFallbacks == 1u);
	requireSame(window, 1.0f);
	const std::vector<std::uint8_t> pixels = affresco::detail::drawFromScratch(window, 1.0f);
	const std::array<int, 3> middle = pixelAt(pixels, 300, 120, 95); // half the tint over white
	CHECK(std::abs(middle[0] - (0x25 + 0xff) / 2) <= 2);
	CHECK(std::abs(middle[1] - (0x63 + 0xff) / 2) <= 2);
	CHECK(std::abs(middle[2] - (0xeb + 0xff) / 2) <= 2);
}
