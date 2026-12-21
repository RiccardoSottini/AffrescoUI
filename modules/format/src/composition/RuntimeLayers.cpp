/// @file
/// format::Runtime's layers (Runtime.hpp, "Layers"): the app's history as a stack, and the person's view of it,
/// kept by the composed version control (ComposedVersions::setLayerView()). Not built yet: the list is the version
/// control's, only the empty view (main's head) is taken, and nothing fades.

#include "ComposedVersions.hpp"
#include "Engine.hpp"

#include <utility>

namespace affresco::format {

namespace {

/// The composed version control a runtime's engine builds on.
/// @param engine The engine.
/// @return It.
ComposedVersions& composedOf(Engine& engine) { return dynamic_cast<ComposedVersions&>(engine.versions); }

} // namespace

std::vector<LayerInfo> Runtime::layers() const { return engine().versions.layers(); }

std::optional<std::string> Runtime::setLayerView(LayerView view) {
	if(!view.empty()) return "layers are not built yet";
	static_cast<void>(composedOf(engine()).setLayerView(std::move(view))); // the empty view replaces nothing
	return std::nullopt;
}

const LayerView& Runtime::layerView() const { return composedOf(engine()).layerView(); }

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): a seam its package fills, with the runtime's state
bool Runtime::fadeLayer([[maybe_unused]] std::string_view key, [[maybe_unused]] float progress) { return false; }

void Runtime::endFade() {}

} // namespace affresco::format
