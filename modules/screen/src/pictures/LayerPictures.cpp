/// @file
/// The pictures of an app's layers (LayerPictures.hpp), the body of Screen::drawLayerPictures().

#include "pictures/LayerPictures.hpp"

#include "affresco/core/Log.hpp"
#include "affresco/render/Window.hpp"

#include <algorithm>
#include <exception>
#include <utility>

namespace affresco::detail {

namespace {

/// A layer a view shows above the base, in stack order.
struct ShownLayer {
	std::string key{};                ///< The layer (LayerInfo::key).
	std::optional<int> proposal = {}; ///< The proposal it is, shown on top of main; none for a landed layer.
};

/// The layers a view shows above the base, in stack order: the landed ones it doesn't hide, bottom first, that can be
/// hidden, then the open proposals it shows, in its order.
/// @param layers The app's layers, bottom first.
/// @param view The view.
/// @return Them.
std::vector<ShownLayer> shownLayers(std::span<const LayerInfo> layers, const LayerView& view) {
	std::vector<ShownLayer> shown;
	for(const LayerInfo& layer : layers) {
		if(layer.kind == LayerKind::Base || layer.kind == LayerKind::Proposal || !layer.hideable) continue;
		if(std::ranges::find(view.hidden, layer.key) == view.hidden.end()) shown.push_back({layer.key, std::nullopt});
	}
	for(const int proposal : view.shown) {
		const auto found = std::ranges::find_if(layers, [proposal](const LayerInfo& layer) {
			return layer.kind == LayerKind::Proposal && layer.proposal == proposal;
		});
		if(found != layers.end()) shown.push_back({found->key, proposal});
	}
	return shown;
}

/// The view that draws the base and the first layers a view shows: the others hidden, or not shown on top.
/// @param view The view.
/// @param shown The layers it shows above the base (shownLayers()).
/// @param count How many of them are drawn.
/// @return The view, without a fade.
LayerView viewUpTo(const LayerView& view, std::span<const ShownLayer> shown, std::size_t count) {
	LayerView drawn;
	drawn.hidden = view.hidden;
	for(std::size_t i = 0; i < shown.size(); ++i) {
		const ShownLayer& layer = shown[i];
		if(layer.proposal) {
			if(i < count) drawn.shown.push_back(*layer.proposal);
		} else if(i >= count) {
			drawn.hidden.push_back(layer.key);
		}
	}
	return drawn;
}

/// What the person sees while the layers are drawn, put back when they are, or when drawing fails or throws: the
/// layers' view and its fade, the proposal or past version previewed, the lenses; until then the runtime's handlers
/// are suspended, so a view drawn runs nothing and starts no morph.
class PutBackView {
public:
	/// Remembers what the person sees and suspends the handlers.
	/// @param versions The version control, whose preview is set aside.
	/// @param runtime The runtime, which shows the views.
	PutBackView(VersionControl& versions, format::Runtime& runtime)
	    : versions_(versions), runtime_(runtime), view_(runtime.layerView()), previewed_(versions.previewing()),
	      commit_(versions.previewedCommit()), current_(view_) {
		runtime_.setHandlersSuspended(true);
	}
	PutBackView(const PutBackView&) = delete;
	PutBackView& operator=(const PutBackView&) = delete;
	PutBackView(PutBackView&&) = delete;
	PutBackView& operator=(PutBackView&&) = delete;
	/// Puts back what the person saw and lets the handlers run again. Never throws: an exception leaving a destructor
	/// ends the program.
	~PutBackView() {
		try {
			showViewAgain();
		} catch(const std::exception& failure) { // e.g. the view failing to compose again
			reportFailure("show the view again", failure.what());
		} catch(...) {
			reportFailure("show the view again", "unknown failure");
		}
		try {
			showPreviewAgain();
		} catch(const std::exception& failure) { // e.g. the proposal's screen failing to rebuild
			reportFailure("show the preview again", failure.what());
		} catch(...) {
			reportFailure("show the preview again", "unknown failure");
		}
		try {
			if(unlensed_) runtime_.setLensesDrawn(true);
		} catch(const std::exception& failure) { // a lens failing to build again: the person's choices are kept
			reportFailure("draw the lenses again", failure.what());
		} catch(...) {
			reportFailure("draw the lenses again", "unknown failure");
		}
		runtime_.setHandlersSuspended(false);
	}

	/// Leaves the person's lenses out and sets their preview aside: the pictures show main through the views.
	void setAside() {
		unlensed_ = true; // before: put back even if leaving them out throws
		runtime_.setLensesDrawn(false);
		if(previewed_ || commit_) {
			switched_ = true;
			versions_.endPreview();
		}
	}
	/// Shows a view of the layers.
	/// @param view It, without a fade.
	/// @return Why it is refused, or std::nullopt.
	std::optional<std::string> show(const LayerView& view) {
		if(view == current_) return std::nullopt;
		std::optional<std::string> refused = runtime_.setLayerView(view);
		if(!refused) current_ = view;
		return refused;
	}

private:
	/// Logs a part of the view that couldn't be put back; never throws, for the destructor.
	/// @param what What couldn't be done.
	/// @param why Why.
	static void reportFailure(const char* what, const char* why) noexcept {
		try {
			log(LogLevel::Error, std::string("AffrescoUI screen: layers: could not ") + what + ": " + why);
			// NOLINTNEXTLINE(bugprone-empty-catch): no memory left to say it; the person's view is what matters
		} catch(...) {
		}
	}
	/// Shows the person's view again, and holds its fade where it was.
	void showViewAgain() {
		LayerView settled = view_;
		settled.fade.reset();
		if(const std::optional<std::string> refused = show(settled))
			log(LogLevel::Warning, "AffrescoUI screen: layers: could not show the view again: " + *refused);
		if(view_.fade) runtime_.fadeLayer(view_.fade->key, view_.fade->progress);
	}
	/// Shows the proposal or past version the person previewed again, if one was set aside.
	void showPreviewAgain() {
		if(!switched_) return;
		if(commit_) {
			if(!versions_.previewCommit(*commit_))
				log(LogLevel::Warning, "AffrescoUI screen: layers: could not show the past version again");
		} else if(previewed_) {
			if(const std::optional<std::string> error = versions_.preview(*previewed_))
				log(LogLevel::Warning, "AffrescoUI screen: layers: could not show the preview again: " + *error);
		}
	}

	VersionControl& versions_;          ///< Whose preview is set aside.
	format::Runtime& runtime_;          ///< Shows the views.
	LayerView view_;                    ///< The person's view.
	std::optional<int> previewed_;      ///< The proposal they previewed, if any.
	std::optional<std::string> commit_; ///< The past version of main they showed, if any.
	LayerView current_;                 ///< The view shown now, but for its fade.
	bool switched_ = false;             ///< Whether the preview was set aside.
	bool unlensed_ = false;             ///< Whether the lenses were left out.
};

} // namespace

std::vector<LayerPlane> layerPlanes(std::span<const LayerInfo> layers, const LayerView& view) {
	const std::vector<ShownLayer> shown = shownLayers(layers, view);
	std::vector<LayerPlane> planes;
	const std::size_t upper = std::min(shown.size(), maxLayerPictures - 1);
	planes.reserve(upper + 1u);
	planes.push_back({std::string(baseLayerKey), viewUpTo(view, shown, 0), 0});
	for(std::size_t k = 1; k <= upper; ++k) {
		const bool top = k == upper;
		planes.push_back({shown[k - 1].key, viewUpTo(view, shown, top ? shown.size() : k), top ? shown.size() - k : 0});
	}
	return planes;
}

RgbImage fitWithin(RgbImage image, int side) {
	if(side < 1 || (image.width <= side && image.height <= side)) return image;
	const double ratio = static_cast<double>(std::max(image.width, image.height)) / side;
	RgbImage fitted;
	fitted.width = std::clamp(static_cast<int>(image.width / ratio), 1, side);
	fitted.height = std::clamp(static_cast<int>(image.height / ratio), 1, side);
	const auto sourceWidth = static_cast<std::size_t>(image.width);
	const auto sourceHeight = static_cast<std::size_t>(image.height);
	const auto width = static_cast<std::size_t>(fitted.width);
	const auto height = static_cast<std::size_t>(fitted.height);
	fitted.rgb.resize(width * height * 3u);
	// Each pixel averages the source pixels it covers: whole rows and columns, at least one of each
	for(std::size_t y = 0; y < height; ++y) {
		const std::size_t top = y * sourceHeight / height;
		const std::size_t bottom = std::max(top + 1u, (y + 1u) * sourceHeight / height);
		for(std::size_t x = 0; x < width; ++x) {
			const std::size_t left = x * sourceWidth / width;
			const std::size_t right = std::max(left + 1u, (x + 1u) * sourceWidth / width);
			const std::size_t count = (bottom - top) * (right - left);
			for(std::size_t c = 0; c < 3; ++c) {
				std::size_t sum = 0;
				for(std::size_t row = top; row < bottom; ++row)
					for(std::size_t column = left; column < right; ++column)
						sum += image.rgb[(row * sourceWidth + column) * 3u + c];
				fitted.rgb[(y * width + x) * 3u + c] = static_cast<std::uint8_t>((sum + count / 2u) / count);
			}
		}
	}
	return fitted;
}

std::vector<std::uint8_t> changedPixels(const RgbImage& picture, const RgbImage* below) {
	const std::size_t pixels = static_cast<std::size_t>(picture.width) * static_cast<std::size_t>(picture.height);
	if(picture.rgb.size() != pixels * 3u) return {};
	if(below && (below->width != picture.width || below->height != picture.height || below->rgb.size() != pixels * 3u))
		return {};
	std::vector<std::uint8_t> rgba(pixels * 4u, 0);
	for(std::size_t p = 0; p < pixels; ++p) {
		const std::size_t at = p * 3u;
		if(below && std::equal(picture.rgb.begin() + static_cast<std::ptrdiff_t>(at),
		                       picture.rgb.begin() + static_cast<std::ptrdiff_t>(at + 3u),
		                       below->rgb.begin() + static_cast<std::ptrdiff_t>(at)))
			continue; // unchanged: clear
		std::copy_n(picture.rgb.begin() + static_cast<std::ptrdiff_t>(at), 3,
		            rgba.begin() + static_cast<std::ptrdiff_t>(p * 4u));
		rgba[p * 4u + 3u] = 255;
	}
	return rgba;
}

std::optional<std::string> drawLayerPictures(VersionControl& versions, format::Runtime& runtime,
                                             const OffscreenImages& images, const LayerView& view, int scale,
                                             std::vector<LayerPicture>& pictures) {
	pictures.clear();
	Window* window = runtime.window();
	if(!window) return "AffrescoUI screen: layers: the screen has no window yet";
	if(images.rendering()) return "AffrescoUI screen: layers: already drawing a picture";
	const std::vector<LayerPlane> planes = layerPlanes(runtime.layers(), view);
	window->runDeferredTasks(); // as a picture for a peer: what the app deferred runs on the view it was meant for

	const int drawnScale = std::clamp(scale, 1, ScreenImages::maxScale);
	std::optional<std::string> failed;
	{
		PutBackView putBack{versions, runtime};
		putBack.setAside();
		RgbImage below;
		for(const LayerPlane& plane : planes) {
			RgbImage drawn;
			if(std::optional<std::string> refused = putBack.show(plane.view)) {
				failed = "AffrescoUI screen: layers: the view of '" + plane.key + "' is refused: " + *refused;
				break;
			}
			failed = images.drawPixels(drawnScale, drawn);
			if(failed) break;
			drawn = fitWithin(std::move(drawn), maxLayerPictureSide);
			const std::vector<std::uint8_t> changed = changedPixels(drawn, pictures.empty() ? nullptr : &below);
			pictures.push_back(
			    {plane.key, encodeRgbaPng(drawn.width, drawn.height, changed), drawn.width, drawn.height, plane.more});
			below = std::move(drawn);
		}
	}
	if(failed) pictures.clear();
	return failed;
}

} // namespace affresco::detail
