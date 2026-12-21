/// @file
/// affresco::Screen's layers (Screen.hpp, "Layers"): the app's history as a stack, the person's view of it kept by the
/// runtime, never in the document, and the pictures of its layers for the exploded view (LayerPictures.hpp).

#include "ScreenImpl.hpp"
#include "pictures/LayerPictures.hpp"

#include <utility>

namespace affresco {

std::vector<LayerInfo> Screen::layers() const { return impl_->runtime.layers(); }

std::optional<std::string> Screen::setLayerView(LayerView view) { return impl_->runtime.setLayerView(std::move(view)); }

const LayerView& Screen::layerView() const { return impl_->runtime.layerView(); }

bool Screen::fadeLayer(std::string_view key, float progress) { return impl_->runtime.fadeLayer(key, progress); }

void Screen::endFade() { impl_->runtime.endFade(); }

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): a seam its package fills, with the screen's window
std::optional<std::string> Screen::drawLayerPictures(const LayerView& view, int scale,
                                                     std::vector<LayerPicture>& pictures) {
	return detail::drawLayerPictures(impl_->repository, impl_->runtime, impl_->images, view, scale, pictures);
}

Connection Screen::onLayersChanged(std::function<void()> listener) {
	return impl_->runtime.onLayersChanged.connect(std::move(listener));
}

} // namespace affresco
