/// @file
/// The exploded view of an app's layers (apps/host/Exploded, modules/screen/src/pictures/LayerPictures): the planes a
/// view is drawn as (the base, each layer shown, at most maxLayerPictures, a hidden layer none), each plane keeping
/// only what its layer changed, the base picture the app's own, the person's view put back after drawing (the
/// document, the lenses, the form), and the view's window over the app's, closed by Escape and Mod+E.

#include "../../../apps/host/Exploded.hpp"
#include "../../../apps/host/HostScreens.hpp"
#include "../../../apps/host/Layers.hpp"
#include "MorphTwins.hpp"
#include "pictures/LayerPictures.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/Bitmap.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using affresco::LayerInfo;
using affresco::LayerKind;
using affresco::LayerPicture;
using affresco::LayerView;
using affresco::detail::LayerPlane;
using affresco::detail::layerPlanes;
using affresco::detail::RgbImage;

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// throws, failing the test

namespace {

#ifdef __APPLE__
constexpr int command = 0x0008; ///< Super: "mod" on macOS.
#else
constexpr int command = 0x0002; ///< Control: "mod" elsewhere.
#endif

/// A small app: two cards and a title, in a window of 240 by 160.
/// Generated test data only.
constexpr const char* cardsScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"window": { "title": "cards", "width": 240, "height": 160 },
	"state": { "title": "Cards" },
	"root": { "id": "root", "color": "#20242c", "children": [
		{ "type": "panel", "id": "first", "x": 16, "y": 16, "width": 96, "height": 64, "color": "#3060c0" },
		{ "type": "panel", "id": "second", "x": 128, "y": 16, "width": 96, "height": 64, "color": "#c06030" }
	] }
})json";

/// A layer of a stack, for the planes' tests.
/// @param key Its key.
/// @param kind What it is.
/// @param hideable Whether a view can hide it.
/// @param proposal The proposal's id, for LayerKind::Proposal.
/// @return It.
LayerInfo layer(std::string key, LayerKind kind, bool hideable = true, int proposal = 0) {
	LayerInfo info;
	info.key = std::move(key);
	info.label = info.key;
	info.kind = kind;
	info.hideable = hideable;
	info.proposal = proposal;
	return info;
}

/// The keys of some planes.
/// @param planes Them.
/// @return Their keys, in order.
std::vector<std::string> keysOf(const std::vector<LayerPlane>& planes) {
	std::vector<std::string> keys;
	keys.reserve(planes.size());
	for(const LayerPlane& plane : planes) keys.push_back(plane.key);
	return keys;
}

/// The pixels of a layer's picture, decoded.
/// @param picture It.
/// @return Its bitmap; the test stops without it.
std::shared_ptr<const affresco::Bitmap> decoded(const LayerPicture& picture) {
	const auto* bytes = reinterpret_cast<const std::uint8_t*>(picture.png.data());
	std::shared_ptr<const affresco::Bitmap> bitmap =
	    affresco::Bitmap::decode({bytes, picture.png.size()}, affresco::Bitmap::Limits{});
	REQUIRE(bitmap);
	return bitmap;
}

/// An app in a hidden window with its layers' host: the panel's and the exploded view's screens from the host's
/// folder.
struct App {
	affresco::Application app{{nullptr, true}};                              ///< Hidden windows.
	affresco::Screen screen = affresco::Screen::fromString(cardsScreen, {}); ///< The app.
	affresco::Window& main = screen.createWindow(app);                       ///< Its window.
	std::unique_ptr<host::Layers> layers{};                                  ///< Its layers.

	/// Opens it.
	App() {
		const std::filesystem::path folder = std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "shared" / "host";
		layers = std::make_unique<host::Layers>(
		    host::Layers::Link{.application = app,
			                   .screen = screen,
			                   .main = main,
			                   .file = {},
			                   .panel = host::hostScreenFile(folder, host::layersScreen, "index.screen.json"),
			                   .exploded = host::hostScreenFile(folder, host::explodedScreen, "index.screen.json")});
		main.render();
	}

	/// Runs the application a moment, for what was posted (a close from the view's own key).
	void settle() {
		main.setTimer(40, [this] { app.quit(); });
		app.run();
	}

	/// A key pressed and released in a window.
	/// @param window The window.
	/// @param key The key.
	/// @param mods The modifiers held.
	static void press(affresco::Window& window, affresco::Key key, affresco::Mods mods = {}) {
		window.routeKey({key, 0, affresco::Action::Press, mods});
		window.routeKey({key, 0, affresco::Action::Release, mods});
	}
};

} // namespace

TEST_CASE("layers explode: the planes are the base and each layer shown, a hidden one none") {
	const std::vector<LayerInfo> stack{layer(std::string(affresco::baseLayerKey), LayerKind::Base, false),
	                                   layer("ana", LayerKind::Author),
	                                   layer("model", LayerKind::Author, false),
	                                   layer("bo", LayerKind::Person),
	                                   layer("proposal:3", LayerKind::Proposal, true, 3),
	                                   layer("proposal:4", LayerKind::Proposal, true, 4)};
	SUBCASE("main's head: the base, then each landed layer that can be hidden; no proposal") {
		const std::vector<LayerPlane> planes = layerPlanes(stack, {});
		CHECK(keysOf(planes) == std::vector<std::string>{std::string(affresco::baseLayerKey), "ana", "bo"});
		CHECK(planes[0].view.hidden == std::vector<std::string>{"ana", "bo"}); // the base: all of them out
		CHECK(planes[1].view.hidden == std::vector<std::string>{"bo"});
		CHECK(planes[2].view.empty()); // the top: the view itself
		CHECK(std::ranges::all_of(planes, [](const LayerPlane& plane) { return plane.more == 0; }));
	}
	SUBCASE("a hidden layer has no plane, and stays hidden in every view") {
		const std::vector<LayerPlane> planes = layerPlanes(stack, {.hidden = {"ana"}, .shown = {}, .fade = {}});
		CHECK(keysOf(planes) == std::vector<std::string>{std::string(affresco::baseLayerKey), "bo"});
		for(const LayerPlane& plane : planes)
			CHECK(std::ranges::find(plane.view.hidden, "ana") != plane.view.hidden.end());
	}
	SUBCASE("a shown proposal is a plane on top, in the view's order") {
		const std::vector<LayerPlane> planes = layerPlanes(stack, {.hidden = {}, .shown = {4, 3}, .fade = {}});
		CHECK(keysOf(planes) ==
		      std::vector<std::string>{std::string(affresco::baseLayerKey), "ana", "bo", "proposal:4", "proposal:3"});
		CHECK(planes[2].view.shown.empty());
		CHECK(planes[3].view.shown == std::vector<int>{4});
		CHECK(planes[4].view.shown == std::vector<int>{4, 3});
	}
	SUBCASE("a fade is never drawn: each plane is settled") {
		const LayerView fading{.hidden = {}, .shown = {}, .fade = affresco::LayerFade{.key = "bo", .progress = 0.5f}};
		for(const LayerPlane& plane : layerPlanes(stack, fading)) CHECK_FALSE(plane.view.fade.has_value());
	}
}

TEST_CASE("layers explode: past maxLayerPictures planes, the rest fold into the top one") {
	std::vector<LayerInfo> stack{layer(std::string(affresco::baseLayerKey), LayerKind::Base, false)};
	for(int i = 0; i < 11; ++i) stack.push_back(layer("author" + std::to_string(i), LayerKind::Author));
	const std::vector<LayerPlane> planes = layerPlanes(stack, {});
	REQUIRE(planes.size() == affresco::maxLayerPictures);
	CHECK(planes.back().key == "author6");
	CHECK(planes.back().more == 4); // author7 to author10
	CHECK(planes.back().view.empty());
	CHECK(planes[planes.size() - 2].more == 0);
}

TEST_CASE("layers explode: a plane keeps what its layer changed, the base every pixel") {
	const RgbImage below{.width = 2, .height = 1, .rgb = {10, 20, 30, 40, 50, 60}};
	const RgbImage above{.width = 2, .height = 1, .rgb = {10, 20, 30, 90, 50, 60}};
	CHECK(affresco::detail::changedPixels(above, &below) == std::vector<std::uint8_t>{0, 0, 0, 0, 90, 50, 60, 255});
	CHECK(affresco::detail::changedPixels(below, nullptr) ==
	      std::vector<std::uint8_t>{10, 20, 30, 255, 40, 50, 60, 255});
	const RgbImage other{.width = 1, .height = 2, .rgb = below.rgb};
	CHECK(affresco::detail::changedPixels(above, &other).empty());
}

TEST_CASE("layers explode: a picture larger than the bound shrinks to fit, its proportions kept") {
	RgbImage large{.width = 4100, .height = 1025, .rgb = {}};
	large.rgb.assign(static_cast<std::size_t>(large.width) * static_cast<std::size_t>(large.height) * 3u, 200);
	const RgbImage fitted = affresco::detail::fitWithin(std::move(large), affresco::maxLayerPictureSide);
	CHECK(fitted.width == affresco::maxLayerPictureSide);
	CHECK(fitted.height == 512);
	CHECK(fitted.rgb.size() == static_cast<std::size_t>(fitted.width) * 512u * 3u);
	CHECK(std::ranges::all_of(fitted.rgb, [](std::uint8_t value) { return value == 200; }));
	const RgbImage small{.width = 3, .height = 2, .rgb = std::vector<std::uint8_t>(18, 7)};
	CHECK(affresco::detail::fitWithin(small, 2048).rgb == small.rgb);
}

TEST_CASE("layers explode: the base picture is the app's picture, at the window's size") {
	App shown;
	std::vector<LayerPicture> pictures;
	REQUIRE_FALSE(shown.screen.drawLayerPictures({}, 1, pictures).has_value());
	REQUIRE(pictures.size() == 1);
	CHECK(pictures[0].key == affresco::baseLayerKey);
	CHECK(pictures[0].width == shown.main.width());
	CHECK(pictures[0].height == shown.main.height());
	CHECK(pictures[0].more == 0);

	const std::filesystem::path file = std::filesystem::temp_directory_path() / "affrescoui-layers-explode-base.ppm";
	REQUIRE(shown.main.saveScreenshot(file, 1.0f));
	const std::optional<RgbImage> app = affresco::detail::readPpm(file);
	std::filesystem::remove(file);
	REQUIRE(app);
	REQUIRE(app->width == pictures[0].width);
	REQUIRE(app->height == pictures[0].height);
	const std::shared_ptr<const affresco::Bitmap> base = decoded(pictures[0]);
	std::vector<std::uint8_t> own;
	for(std::size_t i = 0; i < app->rgb.size(); i += 3)
		own.insert(own.end(), {app->rgb[i], app->rgb[i + 1u], app->rgb[i + 2u], 255});
	CHECK(std::ranges::equal(base->pixels(), own)); // every pixel, opaque
}

TEST_CASE("layers explode: the person's view is back after drawing: the document, the lenses, the form") {
	affresco::Application app({nullptr, true});
	affresco::Screen screen =
	    affresco::test::loadTemplate(std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "flow" / "json");
	screen.setPlaceholderTypes(true);
	affresco::Window& main = screen.createWindow(app);
	main.morph().setEnabled(false);
	main.render();
	bool lensed = false;
	for(const affresco::format::Collection& collection : screen.collections())
		if(!lensed) lensed = screen.setLens(collection.address, "lens.table");
	REQUIRE(lensed);
	const std::vector<affresco::format::FormInfo> forms = screen.forms();
	if(!forms.empty()) CHECK(screen.setForm(forms.front().name));
	main.runDeferredTasks();
	main.render();
	const std::string document = screen.documentJson();
	const std::string state = screen.stateJson();
	const std::string lenses = screen.lensesJson();
	const std::string form = screen.form();

	std::vector<LayerPicture> pictures;
	REQUIRE_FALSE(screen.drawLayerPictures(screen.layerView(), 1, pictures).has_value());
	CHECK_FALSE(pictures.empty());
	CHECK(screen.documentJson() == document);
	CHECK(screen.stateJson() == state);
	CHECK(screen.lensesJson() == lenses);
	CHECK(screen.form() == form);
	CHECK(screen.layerView().empty());
}

TEST_CASE("layers explode: the view opens over the app's window, a plane per picture, and Escape closes it") {
	App shown;
	host::Exploded& exploded = shown.layers->exploded();
	REQUIRE(shown.layers->explode());
	INFO(exploded.error());
	REQUIRE(exploded.isOpen());
	affresco::Screen* view = exploded.opened();
	REQUIRE(view != nullptr);
	CHECK(exploded.planes() == std::vector<std::string>{std::string(affresco::baseLayerKey)});
	CHECK(exploded.pictureBytes() > 0);
	affresco::Window* window = exploded.window();
	REQUIRE(window != nullptr);
	CHECK(window->width() == shown.main.width());
	CHECK(window->height() == shown.main.height());
	CHECK(window->position().x == shown.main.position().x);
	CHECK(window->position().y == shown.main.position().y);
	window->render();
	const affresco::json state = affresco::json::parse(view->stateJson());
	CHECK(state["planes"]["scene"]["nodes"].size() == 1);
	CHECK(state["planes"]["planes"][0]["id"] == "plane-0");

	SUBCASE("Escape") {
		App::press(*window, affresco::Key::Escape);
		shown.settle();
		CHECK_FALSE(exploded.isOpen());
	}
	SUBCASE("Mod+E") {
		App::press(*window, affresco::Key::E, affresco::Mods{command});
		shown.settle();
		CHECK_FALSE(exploded.isOpen());
	}
	SUBCASE("the app's window resized") {
		shown.main.setSize(300, 200);
		shown.settle();
		CHECK_FALSE(exploded.isOpen());
	}
	SUBCASE("explode again: it folds") {
		CHECK(shown.layers->explode()); // closes it
		CHECK_FALSE(exploded.isOpen());
	}
}

TEST_CASE("layers explode: opening the view of Flow, measured") {
	affresco::Application app({nullptr, true});
	affresco::Screen screen =
	    affresco::test::loadTemplate(std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "flow" / "json");
	screen.setPlaceholderTypes(true);
	affresco::Window& main = screen.createWindow(app);
	main.render();
	const std::filesystem::path folder = std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "shared" / "host";
	host::Layers layers({.application = app,
	                     .screen = screen,
	                     .main = main,
	                     .file = {},
	                     .panel = host::hostScreenFile(folder, host::layersScreen, "index.screen.json"),
	                     .exploded = host::hostScreenFile(folder, host::explodedScreen, "index.screen.json")});
	const auto start = std::chrono::steady_clock::now();
	REQUIRE(layers.explode());
	layers.exploded().window()->render();
	const auto took = std::chrono::steady_clock::now() - start;
	MESSAGE("planes: " << layers.exploded().planes().size() << ", picture bytes: " << layers.exploded().pictureBytes()
	                   << ", opened in " << std::chrono::duration_cast<std::chrono::milliseconds>(took).count()
	                   << " ms");
	CHECK(layers.exploded().planes().size() <= affresco::maxLayerPictures);
}

// NOLINTEND(bugprone-unchecked-optional-access)
