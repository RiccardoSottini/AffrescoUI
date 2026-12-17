/// @file
/// Tests that need a window: the renderer draws a morph's presentations and ghosts (affresco/render/Morph.hpp) without
/// touching the layout. An offset moves a subtree's drawing, never its frame, hits or focus, and never records it
/// again; alpha fades a subtree, turned children included; a flight escapes its ancestors' clips; a flight takes no
/// fade of the parent it flies into; a box is clipped where its panel is drawn, a flight's by the window alone; a ghost
/// draws part of the picture shown before; pictures leave them out unless asked; and clearing them gives the frame back
/// exactly. A panel drawn in a wider box shows its children there; the whole window's cross-fade covers the overlays;
/// and an overlay fades with the panels around it.
///
/// Built into affrescoui_window_tests: it draws in a hidden window. The presentations are set by hand, and the
/// ghosts given to a renderer of its own, so that no morph runs.

#include "Headless.hpp"
#include "gl/OpenGlRenderer.hpp"
#include "gl/QuadRenderer.hpp"
#include "paint/PaintCounters.hpp"

#include <affresco/render/Application.hpp>
#include <affresco/render/Morph.hpp>
#include <affresco/render/Panel.hpp>
#include <affresco/render/Transform.hpp>
#include <affresco/render/Window.hpp>

#include <GLFW/glfw3.h>
#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace {

constexpr int width = 200;  ///< The window's width, in units (and pixels: the pictures are at scale 1).
constexpr int height = 120; ///< The window's height.

/// A pixel of a picture: tightly packed RGB, top row first.
struct Pixel {
	int r = 0; ///< Red, 0-255.
	int g = 0; ///< Green.
	int b = 0; ///< Blue.
};

/// Reads a pixel of a picture.
/// @param pixels The picture, width by height.
/// @param x Column.
/// @param y Row, from the top.
/// @return Its colour.
Pixel at(const std::vector<std::uint8_t>& pixels, int x, int y) {
	const std::size_t i =
	    (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 3u;
	REQUIRE(i + 2u < pixels.size());
	return {pixels[i], pixels[i + 1u], pixels[i + 2u]};
}

/// Whether a pixel is a colour, give or take rounding.
/// @param pixel The pixel.
/// @param expected The colour.
/// @return true within 2 of each channel.
bool near(Pixel pixel, Pixel expected) {
	return std::abs(pixel.r - expected.r) <= 2 && std::abs(pixel.g - expected.g) <= 2 &&
	       std::abs(pixel.b - expected.b) <= 2;
}

/// The pixels of a binary PPM as Window::saveScreenshot writes it: what follows its three header lines.
/// @param path The file.
/// @return The pixels, or nothing if it can't be read.
std::vector<std::uint8_t> ppmPixels(const std::filesystem::path& path) {
	std::ifstream in(path, std::ios::binary);
	std::string line;
	for(int header = 0; header < 3; ++header)
		if(!std::getline(in, line)) return {};
	return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

constexpr Pixel white{255, 255, 255}; ///< The window's background.
constexpr Pixel red{255, 0, 0};       ///< The box.
constexpr Pixel blue{0, 0, 255};      ///< The box after it changes.

/// A hidden window with a white root, a red box (20, 20, 40 by 40) and a scrolling panel (0, 70, 100 by 50)
/// holding a green square; Morph off, so only the test presents.
struct Scene {
	affresco::Application app{affresco::ApplicationOptions{
	    .clock = nullptr, .hiddenWindows = true, .morph = affresco::MorphMode::Off}}; ///< Its application.
	affresco::Window& window = app.createWindow("morph presentation", width, height); ///< The window.
	affresco::Panel& box = window.root().add<affresco::Panel>();                      ///< The red box.
	affresco::Panel& scroller = window.root().add<affresco::Panel>();                 ///< The scrolling panel.
	affresco::Panel& square = scroller.add<affresco::Panel>();                        ///< Its green square.

	/// Builds it.
	Scene() {
		window.root().setColor(affresco::Color::hex(0xffffff));
		box.setPosition(affresco::px(20.0f), affresco::px(20.0f));
		box.setSize(affresco::px(40.0f), affresco::px(40.0f));
		box.setColor(affresco::Color::hex(0xff0000));
		scroller.setPosition(affresco::px(0.0f), affresco::px(70.0f));
		scroller.setSize(affresco::px(100.0f), affresco::px(50.0f));
		scroller.setScrollable(false, true);
		square.setPosition(affresco::px(10.0f), affresco::px(10.0f));
		square.setSize(affresco::px(30.0f), affresco::px(30.0f));
		square.setColor(affresco::Color::hex(0x00ff00));
	}
};

/// A renderer of the test's own, in the window's context: it takes ghosts, which Morph would give.
struct OwnRenderer {
	std::unique_ptr<affresco::detail::Renderer> renderer; ///< The renderer.

	/// Creates it in a window's context.
	/// @param window The window.
	explicit OwnRenderer(affresco::Window& window) {
		glfwMakeContextCurrent(window.nativeHandle());
		renderer =
		    affresco::gl::createRenderer(reinterpret_cast<affresco::platform::ProcAddressLoader>(glfwGetProcAddress));
	}

	/// Draws a window's frame offscreen, presented, with some ghosts.
	/// @param window The window.
	/// @param ghosts The ghosts.
	/// @return The pixels.
	std::vector<std::uint8_t> picture(affresco::Window& window, std::span<const affresco::Ghost> ghosts = {}) const {
		affresco::detail::Frame frame = affresco::detail::takeFrame(window);
		frame.presented = true;
		frame.ghosts = ghosts;
		return renderer->drawOffscreen(frame, {width, height});
	}

	/// Draws a window's frame on its canvas, as the screen shows it, then keeps it as the before picture.
	/// @param window The window.
	void keepShown(affresco::Window& window) const {
		renderer->draw(affresco::detail::takeFrame(window), {width, height});
		renderer->keepBeforePicture();
	}
};

} // namespace

TEST_CASE("morph presentation: an offset moves the drawing, not the frame, the hits or the focus") {
	Scene scene;
	const OwnRenderer own(scene.window);
	scene.window.setFocus(&scene.box);
	CHECK(near(at(own.picture(scene.window), 40, 40), red));
	const affresco::Rect frame = scene.box.frame(), bounds = scene.box.bounds();

	scene.box.presentation().dx = 100.0f;
	const std::vector<std::uint8_t> moved = own.picture(scene.window);
	CHECK(near(at(moved, 40, 40), white));
	CHECK(near(at(moved, 140, 40), red));
	CHECK(scene.box.frame() == frame);
	CHECK(scene.box.bounds() == bounds);
	CHECK(scene.window.panelAt({40.0f, 40.0f}) == &scene.box);
	CHECK(scene.window.panelAt({140.0f, 40.0f}) != &scene.box);
	CHECK(scene.window.focusedPanel() == &scene.box);
}

TEST_CASE("morph presentation: an offset subtree is moved, never recorded again") {
	Scene scene;
	const OwnRenderer own(scene.window);
	static_cast<void>(own.picture(scene.window));

	affresco::detail::PaintCounters counters;
	const affresco::detail::CountPaint counting(counters);
	for(const float dy : {10.0f, 25.0f, 40.0f}) {
		CAPTURE(dy);
		counters = {};
		scene.scroller.presentation().dy = -dy; // the scroller and its square
		const std::vector<std::uint8_t> pixels = own.picture(scene.window);
		CHECK(counters.recorded == 0u);
		CHECK(counters.moved >= 2u);
		CHECK(near(at(pixels, 25, static_cast<int>(95.0f - dy)), {0, 255, 0}));
	}
}

TEST_CASE("morph presentation: alpha fades a subtree, a turned child included") {
	Scene scene;
	const OwnRenderer own(scene.window);
	scene.box.setColor(affresco::colors::transparent); // the box holds the child only
	affresco::Panel& turned = scene.box.add<affresco::Panel>();
	turned.setPosition(affresco::px(10.0f), affresco::px(10.0f));
	turned.setSize(affresco::px(20.0f), affresco::px(20.0f));
	turned.setColor(affresco::Color::hex(0x00ff00));
	turned.setTransform(affresco::Affine2::rotation(30.0f));
	CHECK(near(at(own.picture(scene.window), 40, 40), {0, 255, 0}));

	scene.box.presentation().alpha = 0.5f;
	CHECK(near(at(own.picture(scene.window), 40, 40), {128, 255, 128}));
}

TEST_CASE("morph presentation: a flight escapes a scrolling parent's clip") {
	Scene scene;
	const OwnRenderer own(scene.window);
	scene.square.presentation().dx = 120.0f; // out of the scroller, to (130, 80)
	const std::vector<std::uint8_t> clipped = own.picture(scene.window);
	CHECK(near(at(clipped, 145, 95), white));

	scene.square.presentation().flight = true;
	const std::vector<std::uint8_t> pixels = own.picture(scene.window);
	CHECK(near(at(pixels, 145, 95), {0, 255, 0}));
	const Pixel scroller = at(clipped, 25, 95); // where the square was laid out: the scroller's own background
	CHECK(near(at(pixels, 25, 95), scroller));
	CHECK_FALSE(near(scroller, {0, 255, 0}));
}

TEST_CASE("morph presentation: a flight takes no fade of the parent it flies into") {
	Scene scene;
	const OwnRenderer own(scene.window);
	scene.scroller.presentation().alpha = 0.0f; // it enters: not seen yet
	scene.square.presentation().dx = 120.0f;   // flies in from (130, 80), where it was
	scene.square.presentation().flight = true;
	const std::vector<std::uint8_t> pixels = own.picture(scene.window);
	CHECK(near(at(pixels, 145, 95), {0, 255, 0}));
	CHECK(near(at(pixels, 25, 95), white));
	CHECK(pixels == affresco::detail::drawFromScratch(scene.window, 1.0f, true));
}

TEST_CASE("morph presentation: a box is clipped where its panel is drawn, a flight's by the window alone") {
	Scene scene;
	const OwnRenderer own(scene.window);
	scene.box.setPosition(affresco::px(150.0f), affresco::px(20.0f)); // 150 to 190: drawn 100 to the left
	scene.box.presentation().dx = -100.0f;
	scene.box.presentation().box = affresco::Rect{150.0f, 20.0f, 230.0f, 60.0f}; // as wide as it was: past the window
	const std::vector<std::uint8_t> moved = own.picture(scene.window);
	CHECK(near(at(moved, 120, 40), red));
	CHECK(moved == affresco::detail::drawFromScratch(scene.window, 1.0f, true));

	scene.square.setPosition(affresco::px(60.0f), affresco::px(10.0f)); // 60 to 90 in the scroller, 100 wide
	scene.square.presentation().dx = 50.0f;
	scene.square.presentation().box = affresco::Rect{60.0f, 80.0f, 140.0f, 110.0f}; // 80 wide: past the scroller
	scene.square.presentation().flight = true;
	const std::vector<std::uint8_t> flown = own.picture(scene.window);
	CHECK(near(at(flown, 120, 95), {0, 255, 0}));
	CHECK(near(at(flown, 180, 95), {0, 255, 0}));
	CHECK(flown == affresco::detail::drawFromScratch(scene.window, 1.0f, true));
}

TEST_CASE("morph presentation: a ghost draws a part of the before picture somewhere else") {
	Scene scene;
	const OwnRenderer own(scene.window);
	own.keepShown(scene.window);
	scene.box.setColor(affresco::Color::hex(0x0000ff));

	// From (0, 0) to (60, 60): a white band 20 wide above and left of the red box; upside down it would show white
	// at the far corner
	const std::array<affresco::Ghost, 1> ghosts{
	    affresco::Ghost{{0.0f, 0.0f, 60.0f, 60.0f}, {120.0f, 40.0f, 180.0f, 100.0f}}};
	const std::vector<std::uint8_t> pixels = own.picture(scene.window, ghosts);
	CHECK(near(at(pixels, 40, 40), blue));
	CHECK(near(at(pixels, 125, 45), white));
	CHECK(near(at(pixels, 170, 90), red));
	CHECK(near(at(pixels, 150, 70), red));
}

TEST_CASE("morph presentation: a cross-fade at 0.5 is half the old frame, half the new") {
	Scene scene;
	const OwnRenderer own(scene.window);
	own.keepShown(scene.window);
	scene.box.setColor(affresco::Color::hex(0x0000ff));

	const affresco::Rect window{0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)};
	const std::array<affresco::Ghost, 1> ghosts{affresco::Ghost{window, window, 0.5f, false}};
	const std::vector<std::uint8_t> pixels = own.picture(scene.window, ghosts);
	CHECK(near(at(pixels, 40, 40), {128, 0, 128}));
	CHECK(near(at(pixels, 150, 40), white));
}

namespace {

/// Gives the scene's panels a presentation of every kind: offset, alpha, look, box and flight.
/// @param scene The scene.
void presentAll(Scene& scene) {
	affresco::Presentation& box = scene.box.presentation();
	box.dx = 30.0f;
	box.dy = 5.0f;
	box.alpha = 0.75f;
	box.background = affresco::Color::hex(0x8844cc);
	box.radius = 8.0f;
	box.border = affresco::Color::hex(0x112233);
	box.borderWidth = 2.0f;
	box.box = affresco::Rect{20.0f, 20.0f, 80.0f, 50.0f};
	affresco::Presentation& square = scene.square.presentation();
	square.dx = 110.0f;
	square.dy = -60.0f;
	square.flight = true;
	scene.scroller.presentation().alpha = 0.5f;
}

} // namespace

TEST_CASE("morph presentation: pictures leave the presentations out unless asked") {
	Scene scene;
	const std::vector<std::uint8_t> settled = affresco::detail::drawOffscreen(scene.window, 1.0f);
	presentAll(scene);

	const std::filesystem::path path = std::filesystem::temp_directory_path() / "affrescoui-morph-presentation.ppm";
	REQUIRE(scene.window.saveScreenshot(path, 1.0f));
	CHECK(ppmPixels(path) == settled);
	CHECK(affresco::detail::drawOffscreen(scene.window, 1.0f) == settled);
	CHECK(affresco::detail::drawFromScratch(scene.window, 1.0f) == settled);

	// Presented, the retained frame is the frame drawn from scratch, before and after the pictures without them
	REQUIRE(scene.window.saveScreenshot(path, 1.0f, true));
	const std::vector<std::uint8_t> presented = ppmPixels(path);
	CHECK(presented != settled);
	CHECK(presented == affresco::detail::drawFromScratch(scene.window, 1.0f, true));
	CHECK(affresco::detail::drawOffscreen(scene.window, 1.0f) == settled);
	REQUIRE(scene.window.saveScreenshot(path, 1.0f, true));
	CHECK(ppmPixels(path) == presented);
	std::filesystem::remove(path);
}

TEST_CASE("morph presentation: with a turned child, the retained frame is the frame drawn from scratch") {
	Scene scene;
	affresco::Panel& turned = scene.box.add<affresco::Panel>();
	turned.setPosition(affresco::px(5.0f), affresco::px(5.0f));
	turned.setSize(affresco::px(20.0f), affresco::px(20.0f));
	turned.setColor(affresco::Color::hex(0x00ff00));
	turned.setTransform(affresco::Affine2::rotation(30.0f));
	presentAll(scene);
	turned.presentation().dx = 4.0f;

	const std::filesystem::path path = std::filesystem::temp_directory_path() / "affrescoui-morph-turned.ppm";
	REQUIRE(scene.window.saveScreenshot(path, 1.0f, true));
	CHECK(ppmPixels(path) == affresco::detail::drawFromScratch(scene.window, 1.0f, true));
	std::filesystem::remove(path);
}

TEST_CASE("morph presentation: clearing every presentation gives the frame back, with no damage left") {
	Scene scene;
	const OwnRenderer own(scene.window);
	const std::vector<std::uint8_t> before = own.picture(scene.window);
	presentAll(scene);
	CHECK(own.picture(scene.window) != before);

	scene.box.clearPresentation();
	scene.scroller.clearPresentation();
	scene.square.clearPresentation();
	CHECK(own.picture(scene.window) == before);
	CHECK(own.picture(scene.window) == before);
}

TEST_CASE("morph presentation: a presentation damages where the subtree was and is, then nothing") {
	Scene scene;
	glfwMakeContextCurrent(scene.window.nativeHandle());
	affresco::gl::QuadRenderer renderer;
	static_cast<void>(renderer.refresh(affresco::detail::takeFrame(scene.window)));

	scene.box.presentation().dx = 100.0f;
	const affresco::detail::Refreshed moved = renderer.refresh(affresco::detail::takeFrame(scene.window));
	REQUIRE(moved.damage);
	const affresco::Rect area = moved.damage.value_or(affresco::Rect{});
	CHECK(area.left <= 20.0f);
	CHECK(area.right >= 160.0f);
	CHECK(area.top <= 20.0f);
	CHECK(area.bottom >= 60.0f);
	CHECK(area.bottom < 70.0f); // not the scroller below
	CHECK(moved.presented);

	scene.box.clearPresentation();
	const affresco::detail::Refreshed cleared = renderer.refresh(affresco::detail::takeFrame(scene.window));
	REQUIRE(cleared.damage);
	CHECK(cleared.damage.value_or(affresco::Rect{}).right >= 160.0f);
	CHECK_FALSE(cleared.presented);
	CHECK_FALSE(renderer.refresh(affresco::detail::takeFrame(scene.window)).damage);
}

TEST_CASE("morph presentation: a panel drawn in a wider box shows its children there, then clips them again") {
	Scene scene;
	const OwnRenderer own(scene.window);
	scene.square.presentation().dx = 120.0f; // out of the scroller, to (130, 80)
	CHECK(near(at(own.picture(scene.window), 145, 95), white));

	scene.scroller.presentation().box = affresco::Rect{0.0f, 70.0f, 200.0f, 120.0f}; // as wide as it was before
	const std::vector<std::uint8_t> boxed = own.picture(scene.window);
	CHECK(near(at(boxed, 145, 95), {0, 255, 0}));
	CHECK(boxed == affresco::detail::drawFromScratch(scene.window, 1.0f, true));

	scene.scroller.clearPresentation();
	CHECK(near(at(own.picture(scene.window), 145, 95), white));
}

namespace {

/// Adds a blue overlay of 40 by 20 under the scene's box, held by a panel.
/// @param scene The scene.
/// @param holder The panel that holds it: the root, or the box.
/// @return The overlay.
affresco::Panel& addOverlay(Scene& scene, affresco::Panel& holder) {
	scene.box.setId("anchor");
	affresco::Panel& overlay = holder.add<affresco::Panel>();
	overlay.setOverlay("anchor", affresco::Placement::Below);
	overlay.setSize(affresco::px(40.0f), affresco::px(20.0f));
	overlay.setColor(affresco::Color::hex(0x0000ff));
	return overlay;
}

} // namespace

TEST_CASE("morph presentation: the whole window's cross-fade covers the overlays") {
	Scene scene;
	affresco::Panel& overlay = addOverlay(scene, scene.window.root());
	const OwnRenderer own(scene.window);
	own.keepShown(scene.window);
	REQUIRE(near(at(own.picture(scene.window), 40, 65), blue));
	overlay.setColor(affresco::Color::hex(0x00ff00));

	const affresco::Rect window{0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)};
	const std::array<affresco::Ghost, 1> ghosts{affresco::Ghost{window, window, 1.0f, true}};
	CHECK(near(at(own.picture(scene.window, ghosts), 40, 65), blue)); // all the old frame, the overlay's included
}

TEST_CASE("morph presentation: an overlay fades with the panels around it") {
	Scene scene;
	static_cast<void>(addOverlay(scene, scene.box));
	const OwnRenderer own(scene.window);
	REQUIRE(near(at(own.picture(scene.window), 40, 65), blue));

	scene.box.presentation().alpha = 0.5f;
	const std::vector<std::uint8_t> faded = own.picture(scene.window);
	CHECK(near(at(faded, 40, 65), {128, 128, 255}));
	CHECK(faded == affresco::detail::drawFromScratch(scene.window, 1.0f, true));
}
