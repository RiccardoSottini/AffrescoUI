#pragma once

/// @file
/// The pictures of an app's layers, for the exploded view (Screen::drawLayerPictures()): the base, then each visible
/// layer added in stack order, drawn offscreen one view after another; each plane but the base keeps only the pixels
/// its layer changed. The person's view is put back after, whatever fails.

#include "affresco/core/Layers.hpp"
#include "affresco/core/VersionControl.hpp"
#include "affresco/format/Runtime.hpp"

#include "pictures/OffscreenImages.hpp"
#include "Png.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace affresco::detail {

/// One plane of the exploded view: the layer it adds, and the view that draws it with every plane below.
struct LayerPlane {
	std::string key{};    ///< The layer it adds (LayerInfo::key); baseLayerKey for the base.
	LayerView view{};     ///< The view drawn for it: the base and the layers up to it; never a fade.
	std::size_t more = 0; ///< The layers above it folded into it (LayerPicture::more).
};

/// The planes a view of some layers is drawn as: the base, then each layer the view shows, in stack order (the landed
/// ones bottom first, then the shown proposals in the view's order), at most maxLayerPictures, the rest folded into
/// the top one. A layer that can't be hidden is in every picture, so it has no plane of its own; nor has a hidden
/// one.
/// @param layers The app's layers, bottom first (Screen::layers()).
/// @param view The view whose layers are drawn.
/// @return The planes, the base first; their last view shows what @p view shows.
[[nodiscard]] std::vector<LayerPlane> layerPlanes(std::span<const LayerInfo> layers, const LayerView& view);

/// A picture fitted within a square: as it is when it fits, else shrunk to fit (each pixel the average of those it
/// covers), its proportions kept.
/// @param image The picture.
/// @param side The widest and tallest it may be, in pixels (at least 1).
/// @return The picture fitted.
[[nodiscard]] RgbImage fitWithin(RgbImage image, int side);

/// The pixels a picture changed from the one below it, as RGBA: those that differ, opaque, and the rest clear; every
/// pixel, opaque, when there is none below.
/// @param picture The picture.
/// @param below The picture below it, of the same size, or nullptr for the base.
/// @return width * height * 4 bytes, top row first; empty if the sizes differ.
[[nodiscard]] std::vector<std::uint8_t> changedPixels(const RgbImage& picture, const RgbImage* below);

/// Draws the pictures of a view's layers (Screen::drawLayerPictures()): each plane's view shown in turn and drawn
/// offscreen without the person's lenses (a lens replaces nodes, and with them the changes a layer made), in the form
/// they see, with the runtime's handlers suspended, so nothing runs, no morph starts and no frame is presented. Then
/// the person's view is put back as it was (the layers' view and its fade, a preview, the lenses), whatever fails.
/// Main thread only.
/// @param versions The app's version control, whose preview is set aside while drawing.
/// @param runtime The app's runtime, which has the window and shows the views.
/// @param images The app's pictures, which draw the window (OffscreenImages::drawPixels()).
/// @param view The view whose layers are drawn.
/// @param scale Pixels per window unit, 1 to ScreenImages::maxScale.
/// @param pictures Receives a picture per plane, the base first (cleared first).
/// @return Why they can't be drawn (no window, a picture being drawn, a view refused), or std::nullopt.
[[nodiscard]] std::optional<std::string> drawLayerPictures(VersionControl& versions, format::Runtime& runtime,
                                                           const OffscreenImages& images, const LayerView& view,
                                                           int scale, std::vector<LayerPicture>& pictures);

} // namespace affresco::detail
