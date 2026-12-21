/// @file
/// The seams of an app's layers (affresco/core/Layers.hpp): a new history lists only its base and composes main's
/// head for the empty view, a view of layers the app doesn't have is left out, the Layers tool is there but offered
/// nowhere, and the empty view changes no document.

#include "Headless.hpp"
#include "Helpers.hpp"
#include "window/Toolboxing.hpp"

#include <affresco/affresco.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// A small screen with one label.
constexpr const char* labelScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"state": { "count": 0 },
	"root": { "type": "label", "id": "count", "text": "Count" }
})json";

} // namespace

TEST_CASE("layers seams: a new history lists only the base, refuses to hide it, and its empty view is the head") {
	const affresco::format::Rules rules;
	const affresco::vcs::Repository repository(rules, affresco::test::permissionsScreen());
	const std::vector<affresco::LayerInfo> layers = repository.layers();
	REQUIRE(layers.size() == 1);
	CHECK(layers[0].key == affresco::baseLayerKey);
	CHECK_FALSE(layers[0].hideable);
	affresco::LayerView view;
	view.hidden.emplace_back(affresco::baseLayerKey);
	const affresco::LayerComposition composed = repository.composeLayers(view);
	CHECK(composed.error.value_or("") == "layers: 'revision:0' can't be hidden: it is the app as loaded");
	CHECK(composed.document.is_null());
	CHECK(composed.overlaps.empty());
	const affresco::LayerComposition head = repository.composeLayers(affresco::LayerView{});
	CHECK_FALSE(head.error);
	CHECK(head.document == repository.document());
}

TEST_CASE("layers seams: the Layers tool is there, offered nowhere, and Mod+Y chooses nothing") {
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock);
	std::vector<affresco::Tool> tools;
	window->onToolChanged.connect([&tools](affresco::Tool tool) { tools.push_back(tool); });
	CHECK_FALSE(window->toolOffered(affresco::Tool::Layers));
	window->setToolboxOpen(true);
	window->routeKey({affresco::Key::Y, 0, affresco::Action::Press, affresco::Mods{affresco::detail::commandModifier}});
	CHECK(tools.empty());
	CHECK(window->tool() == affresco::Tool::Use);
	window->setLayerMarks(affresco::LayerMarks{}); // nothing to mark, nothing drawn
}

TEST_CASE("layers seams: the empty view changes no document, and a view of no layer is left out") {
	affresco::Screen screen = affresco::Screen::fromString(labelScreen);
	const std::string before = screen.documentJson();
	const int revision = screen.revision();
	int changes = 0;
	screen.onLayersChanged([&changes] { ++changes; });
	const std::vector<affresco::LayerInfo> layers = screen.layers(); // a new history: its base only
	REQUIRE(layers.size() == 1);
	CHECK(layers[0].key == affresco::baseLayerKey);
	CHECK(screen.setLayerView(affresco::LayerView{}) == std::nullopt);
	CHECK(screen.layerView().empty());
	affresco::LayerView hidden;
	hidden.hidden.emplace_back("someone");
	CHECK_FALSE(screen.setLayerView(hidden).has_value()); // a key that names no layer is left out
	CHECK(screen.layerView().empty());
	CHECK_FALSE(screen.fadeLayer("someone", 0.5f));
	screen.endFade();
	std::vector<affresco::LayerPicture> pictures;
	CHECK(screen.drawLayerPictures(affresco::LayerView{}, 1, pictures).has_value());
	CHECK(pictures.empty());
	CHECK(screen.documentJson() == before);
	CHECK(screen.revision() == revision);
	CHECK(changes == 0);
}
