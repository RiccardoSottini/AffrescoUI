/// @file
/// host::Exploded: the exploded view's window and its planes: a scene of a textured plane per layer's picture, spaced
/// in depth, the base at the back, and the clip that moves them apart.

#include "Exploded.hpp"
#include "HostScreens.hpp"

#include <affresco/core/Assets.hpp>
#include <affresco/core/Json.hpp>
#include <affresco/format/Locale.hpp>

#include <algorithm>
#include <cstddef>
#include <exception>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace host {

namespace {

using affresco::json;

constexpr float planeGap = 0.45f;     ///< Between two planes apart, in scene units; a plane is 2 units tall.
constexpr float stackedGap = 0.002f;  ///< Between two planes stacked, so that none hides another before they part.
constexpr float materialAlpha = 0.9f; ///< How opaque the planes above the base are: the ones behind show through.

/// The scene id of a plane.
/// @param index Its place in the stack, the base 0.
/// @return "plane-<index>".
[[nodiscard]] std::string planeId(std::size_t index) { return "plane-" + std::to_string(index); }

/// A plane's node, material and picture, added to a scene: facing the camera (the primitive plane turned to face
/// +Z), as wide as the app's window is for its height, stacked at the start (the clip moves it).
/// @param scene The scene, its "nodes", "materials" and "textures" lists.
/// @param index Its place in the stack, the base 0.
/// @param picture Its layer's picture.
/// @param aspect The app's window's width for its height.
void addPlane(json& scene, std::size_t index, const affresco::LayerPicture& picture, float aspect) {
	const std::string id = planeId(index);
	const bool base = index == 0;
	scene["textures"].push_back(
	    {{"id", id}, {"image", "data:image/png;base64," + affresco::encodeBase64(picture.png)}});
	// Black lit, its picture as its own light: the app's colours whatever the lighting; the picture's alpha cuts
	// out what the layer didn't change
	scene["materials"].push_back({{"id", id},
	                              {"baseColor", {0.0f, 0.0f, 0.0f, base ? 1.0f : materialAlpha}},
	                              {"emissive", {1.0f, 1.0f, 1.0f}},
	                              {"metallic", 0.0f},
	                              {"roughness", 1.0f},
	                              {"alphaMode", base ? "opaque" : "blend"},
	                              {"doubleSided", true},
	                              {"castsShadow", false},
	                              {"textures", {{"baseColor", id}, {"emissive", id}}}});
	scene["nodes"].push_back({{"id", id},
	                          {"mesh", "plane"},
	                          {"material", id},
	                          {"translation", {0.0f, 0.0f, static_cast<float>(index) * stackedGap}},
	                          {"rotationDegrees", {90.0f, 0.0f, 0.0f}},
	                          {"scale", {aspect, 1.0f, 1.0f}}});
}

/// The clip that moves the planes apart: at time 0 stacked, at time 1 each a gap in front of the one below.
/// @param count The planes.
/// @return The clips, one.
[[nodiscard]] json spreadClip(std::size_t count) {
	json tracks = json::array();
	for(std::size_t i = 1; i < count; ++i) {
		const auto place = static_cast<float>(i);
		tracks.push_back({{"node", planeId(i)},
		                  {"path", "translation"},
		                  {"interpolation", "linear"},
		                  {"times", {0.0f, 1.0f}},
		                  {"values", {0.0f, 0.0f, place * stackedGap, 0.0f, 0.0f, place * planeGap}}});
	}
	return json::array({{{"name", "spread"}, {"tracks", std::move(tracks)}}});
}

/// What the view shows of the planes (state.planes): the scene, the clip, the camera, and the legend, top first.
/// @param pictures The layers' pictures, the base first.
/// @param layers The app's layers, for their labels.
/// @param aspect The app's window's width for its height.
/// @return It.
[[nodiscard]] json planesOf(const std::vector<affresco::LayerPicture>& pictures,
                            const std::vector<affresco::LayerInfo>& layers, float aspect) {
	json scene = {{"nodes", json::array()}, {"materials", json::array()}, {"textures", json::array()}};
	json legend = json::array();
	for(std::size_t i = 0; i < pictures.size(); ++i) {
		addPlane(scene, i, pictures[i], aspect);
		const auto layer = std::ranges::find(layers, pictures[i].key, &affresco::LayerInfo::key);
		const std::string label = layer == layers.end() ? pictures[i].key : layer->label;
		legend.insert(legend.begin(), json{{"id", planeId(i)}, {"label", label}, {"more", pictures[i].more}});
	}
	const float depth = static_cast<float>(pictures.empty() ? 0 : pictures.size() - 1u) * planeGap;
	const json camera = {{"target", {0.0f, 0.0f, depth / 2.0f}},
	                     {"yaw", -0.6f},
	                     {"pitch", 0.3f},
	                     {"distance", 2.6f + 1.4f * std::max(aspect, 1.0f) + depth}};
	return {{"scene", std::move(scene)},
	        {"animations", spreadClip(pictures.size())},
	        {"camera", camera},
	        {"planes", std::move(legend)}};
}

/// The call's arguments, an object even if they are malformed.
/// @param text Their JSON text.
/// @return The object.
[[nodiscard]] json argumentsOf(const std::string& text) {
	json arguments = json::parse(text, nullptr, false);
	return arguments.is_object() ? arguments : json::object();
}

} // namespace

Exploded::Exploded(Layers& layers, const Layers::Link& link)
    : layers_(layers), link_(link), self_(std::make_shared<Exploded*>(this)) {}

Exploded::~Exploded() {
	self_.reset(); // a close posted for it does nothing now
	close();
}

bool Exploded::open() {
	if(window_ != nullptr) {
		window_->focus();
		return true;
	}
	std::vector<affresco::LayerPicture> pictures;
	if(std::optional<std::string> why = link_.screen.drawLayerPictures(layers_.view(), 1, pictures)) {
		error_ = std::move(*why);
		return false;
	}
	const float aspect =
	    static_cast<float>(std::max(link_.main.width(), 1)) / static_cast<float>(std::max(link_.main.height(), 1));
	planes_ = planesOf(pictures, link_.screen.layers(), aspect).dump(-1, ' ', false, json::error_handler_t::replace);
	keys_.clear();
	bytes_ = 0;
	for(const affresco::LayerPicture& picture : pictures) {
		keys_.push_back(picture.key);
		bytes_ += picture.png.size();
	}
	try {
		openWindow();
	} catch(const std::exception& failure) { // the host's screen file missing or broken
		close();
		error_ = std::string("the exploded view can't be shown: ") + failure.what();
		return false;
	}
	error_.clear();
	return true;
}

void Exploded::openWindow() {
	own_.emplace(readHostScreen(link_.exploded));
	own_->setLocale(affresco::format::systemLocale());
	registerCalls();
	++opening_;
	window_ = &link_.application.createWindow(
	    "Layers", link_.main.width(), link_.main.height(), link_.main,
	    {.decorated = false, .floating = false, .position = link_.main.position(), .focusOnShow = false});
	closing_ = window_->onCloseRequested.connect([this](affresco::CloseRequest& request) {
		request.keepOpen = true; // it goes as Escape does: once its event is over
		closeLater();
	});
	resized_ = link_.main.onResize.connect([this](const affresco::ResizeEvent&) { closeLater(); });
	own_->setExecutor(&link_.application);
	own_->build(*window_);
	opened_ = &*own_;
}

void Exploded::registerCalls() {
	own_->onCall("exploded.planes", [this](const std::string&) { return planes_; });
	own_->onCall("exploded.pick", [this](const std::string& text) {
		const json id = argumentsOf(text).value("id", json());
		for(std::size_t i = 0; i < keys_.size(); ++i)
			if(id.is_string() && id.get_ref<const std::string&>() == planeId(i)) pick(keys_[i]);
		return std::string("null");
	});
	own_->onCall("exploded.close", [this](const std::string&) {
		closeLater();
		return std::string("null");
	});
}

void Exploded::close() {
	if(resized_ != 0) link_.main.onResize.disconnect(resized_);
	resized_ = 0;
	opened_ = nullptr;
	own_.reset(); // before its window
	if(window_ != nullptr) {
		window_->onCloseRequested.disconnect(closing_);
		link_.application.destroyWindow(*window_);
	}
	window_ = nullptr;
	closing_ = 0;
	planes_.clear();
	keys_.clear();
	bytes_ = 0;
}

void Exploded::closeLater() {
	link_.application.post([weak = std::weak_ptr<Exploded*>(self_), opening = opening_] {
		const std::shared_ptr<Exploded*> alive = weak.lock();
		if(alive && (*alive)->opening_ == opening) (*alive)->close();
	});
}

bool Exploded::isOpen() const noexcept { return opened_ != nullptr; }

affresco::Screen* Exploded::opened() const noexcept { return opened_; }

void Exploded::pick(std::string_view key) { layers_.select(key); }

} // namespace host
