/// @file
/// The seams of an app's layers before they are built (affresco/core/Layers.hpp): no layer is listed, a view of
/// layers the app doesn't have is left out, the Layers tool is there but offered nowhere, and the empty view changes
/// no document.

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

TEST_CASE("layers seams: a history lists no layer yet and refuses every view with the reason") {
	const affresco::format::Rules rules;
	const affresco::vcs::Repository repository(rules, affresco::test::permissionsScreen());
	CHECK(repository.layers().empty());
	affresco::LayerView view;
	view.hidden.emplace_back(affresco::baseLayerKey);
	const affresco::LayerComposition composed = repository.composeLayers(view);
	CHECK(composed.error.value_or("") == "layers are not built yet");
	CHECK(composed.document.is_null());
	CHECK(composed.overlaps.empty());
	CHECK(repository.composeLayers(affresco::LayerView{}).error == composed.error); // even main's head, for now
}

TEST_CASE("layers seams: the Layers tool is there, offered nowhere, and Mod+Y chooses nothing") {
	ManualClock clock;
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
	CHECK(screen.layers().empty());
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
