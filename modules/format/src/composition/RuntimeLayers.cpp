/// @file
/// format::Runtime's layers (Runtime.hpp, "Layers"): the app's history as a stack, the person's view of it, kept by
/// the composed version control (ComposedVersions::setLayerView()), and a layer faded by the person's hand, Morph held
/// between the view without it and the view with it.

#include "ComposedVersions.hpp"
#include "Engine.hpp"

#include <algorithm>
#include <charconv>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

/// The composed version control a runtime's engine builds on.
/// @param engine The engine.
/// @return It.
ComposedVersions& composedOf(Engine& engine) { return dynamic_cast<ComposedVersions&>(engine.versions); }

/// A view with a layer put in or taken out, and no fade: a proposal is shown or not, any other layer hidden or not.
/// @param view The view.
/// @param key The layer (LayerInfo::key).
/// @param in true for the view with the layer, false for the view without it.
/// @return The view.
LayerView withLayer(LayerView view, std::string_view key, bool in) {
	view.fade.reset();
	if(key.starts_with(proposalLayerPrefix)) {
		const std::string_view digits = key.substr(proposalLayerPrefix.size());
		int id = 0;
		static_cast<void>(std::from_chars(digits.data(), digits.data() + digits.size(), id));
		std::erase(view.shown, id);
		if(in) view.shown.insert(std::ranges::upper_bound(view.shown, id), id); // in stack order, lowest first
		return view;
	}
	std::erase_if(view.hidden, [key](const std::string& each) { return each == key; });
	if(!in) view.hidden.emplace_back(key);
	return view;
}

/// The window a fade holds Morph in, when Morph runs there: none without a window, with Morph off or under
/// reduced motion (Morph skips every change then), and the fade steps from one end to the other at half way.
/// @param engine The engine.
/// @return It, or nullptr.
Window* morphingWindow(const Engine& engine) {
	Window* window = engine.window;
	return window && window->morph().enabled() && !window->reducedMotion() ? window : nullptr;
}

/// Whether a layer can be faded: a proposal, or a layer the person can hide.
/// @param all The layers (Runtime::layers()).
/// @param key The layer (LayerInfo::key).
/// @return true if it can.
bool fadeable(const std::vector<LayerInfo>& all, std::string_view key) {
	const auto layer = std::ranges::find(all, key, &LayerInfo::key);
	if(layer == all.end()) return false;
	return layer->kind == LayerKind::Proposal || (layer->hideable && layer->kind != LayerKind::Base);
}

/// Starts a fade with Morph held between two views: the one without the layer drawn settled and captured, then the
/// one with it shown, at a progress.
/// @param window The window Morph runs in (morphingWindow()).
/// @param composed The composed version control showing the views.
/// @param without The view without the layer.
/// @param with The view with it, with its fade.
/// @param progress Where Morph waits, 0 to 1.
/// @return false if a view can't be shown (nothing is held then).
bool holdFade(Window& window, ComposedVersions& composed, LayerView without, LayerView with, float progress) {
	Morph& morph = window.morph();
	if(composed.setLayerView(std::move(without))) return false;
	window.render(); // lays it out
	morph.settle();
	window.render(); // draws it settled: the fade's before picture is the frame drawn last
	morph.hold();    // before the capture, so the fade waits at 0 for its progress
	morph.capture(MorphCause::Scrub);
	if(composed.setLayerView(std::move(with))) {
		morph.settle();
		morph.release();
		return false;
	}
	window.render();
	morph.setProgress(progress);
	return true;
}

} // namespace

std::vector<LayerInfo> Runtime::layers() const { return engine().versions.layers(); }

std::optional<std::string> Runtime::setLayerView(LayerView view) {
	endFade(); // a fade is the person's hand on one layer: a view chosen ends it first
	view.fade.reset();
	return composedOf(engine()).setLayerView(std::move(view));
}

const LayerView& Runtime::layerView() const { return composedOf(engine()).layerView(); }

void Runtime::setLayersDrawn(bool drawn) { composedOf(engine()).setLayersDrawn(drawn); }

// The two views are built when the fade starts, as the film holds a step between two commits: the view without the
// layer is drawn settled and captured, the view with it is shown, and Morph waits between them. Each later call only
// moves the progress, unless something ended the morph meanwhile (a peer's revision): the fade starts again from there
bool Runtime::fadeLayer(std::string_view key, float progress) {
	Engine& engine = this->engine();
	ComposedVersions& composed = composedOf(engine);
	const float t = progress >= 0.0f ? std::min(progress, 1.0f) : 0.0f; // NaN too
	Window* window = morphingWindow(engine);
	const LayerView& view = composed.layerView();
	if(view.fade && view.fade->key == key && (!window || window->morph().running())) {
		LayerView next = window ? view : withLayer(view, key, t >= 0.5f); // without Morph, the nearer end
		next.fade = LayerFade{std::string(key), t};
		if(window) window->morph().setProgress(t);
		return !composed.setLayerView(std::move(next)).has_value(); // only the progress, or the end, changes
	}
	endFade();
	if(!fadeable(layers(), key)) return false;
	LayerView without = withLayer(composed.layerView(), key, false);
	LayerView with = withLayer(composed.layerView(), key, true);
	with.fade = LayerFade{std::string(key), t};
	if(window) return holdFade(*window, composed, std::move(without), std::move(with), t);
	LayerView nearer = t >= 0.5f ? std::move(with) : std::move(without);
	nearer.fade = LayerFade{std::string(key), t};
	return !composed.setLayerView(std::move(nearer)).has_value();
}

// Let go at half way or more, the held morph runs on to the view with the layer; before, the view without it is
// shown at once, since what is drawn is already near it
void Runtime::endFade() {
	Engine& engine = this->engine();
	ComposedVersions& composed = composedOf(engine);
	const LayerView& view = composed.layerView();
	if(!view.fade) return;
	const std::string key = view.fade->key;
	const bool in = view.fade->progress >= 0.5f;
	LayerView settled = withLayer(view, key, in);
	Window* window = morphingWindow(engine);
	if(!window || !window->morph().running()) {
		static_cast<void>(composed.setLayerView(std::move(settled))); // the end shown already, or the head moved on
		return;
	}
	Morph& morph = window->morph();
	if(in) {
		morph.release();
		static_cast<void>(composed.setLayerView(std::move(settled))); // the view shown: only the fade goes
		return;
	}
	morph.settle();
	morph.release();
	morph.setEnabled(false); // the step back is at once
	static_cast<void>(composed.setLayerView(std::move(settled)));
	window->render();
	morph.setEnabled(true);
}

} // namespace affresco::format
