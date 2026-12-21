/// @file
/// host::LayersWindow: the Layers panel's window, its rows and its calls, and the marks it keeps on the app's
/// window (the corner mark and the overlaps' outlines).

#include "LayersWindow.hpp"

#include "HostScreens.hpp"

#include <affresco/core/Log.hpp>
#include <affresco/format/Locale.hpp>

#include <algorithm>
#include <cmath>
#include <exception>
#include <string>
#include <utility>

namespace host {

namespace {

using affresco::json;

/// What a call answers when it can't do what it was asked: `{"error": message}`.
/// @param message Why.
/// @return The answer's JSON text.
[[nodiscard]] std::string errorAnswer(const std::string& message) { return json({{"error", message}}).dump(); }

/// What a call answers: nothing when it was done, else why not.
/// @param error Why it couldn't be done, or std::nullopt.
/// @return The answer's JSON text.
[[nodiscard]] std::string answer(const std::optional<std::string>& error) {
	return error ? errorAnswer(*error) : json::object().dump();
}

/// The call's arguments, an object even if they are malformed.
/// @param text Their JSON text.
/// @return The object.
[[nodiscard]] json argumentsOf(const std::string& text) {
	json arguments = json::parse(text, nullptr, false);
	return arguments.is_object() ? arguments : json::object();
}

/// A text argument.
/// @param arguments The call's arguments.
/// @param name Its name.
/// @return It; empty if it is missing or isn't a text.
[[nodiscard]] std::string textOf(const json& arguments, const char* name) {
	const auto found = arguments.find(name);
	return found != arguments.end() && found->is_string() ? found->get<std::string>() : std::string();
}

/// A number argument.
/// @param arguments The call's arguments.
/// @param name Its name.
/// @return It; std::nullopt if it is missing or isn't a finite number.
[[nodiscard]] std::optional<double> numberOf(const json& arguments, const char* name) {
	const auto found = arguments.find(name);
	if(found == arguments.end() || !found->is_number()) return std::nullopt;
	const auto number = found->get<double>();
	return std::isfinite(number) ? std::optional<double>(number) : std::nullopt;
}

/// The name a layer's kind has in the panel's rows.
/// @param kind The kind.
/// @return "base", "gestures", "person", "author", "feature" or "proposal".
[[nodiscard]] const char* kindName(affresco::LayerKind kind) noexcept {
	switch(kind) {
	case affresco::LayerKind::Base:
		return "base";
	case affresco::LayerKind::Gestures:
		return "gestures";
	case affresco::LayerKind::Person:
		return "person";
	case affresco::LayerKind::Author:
		return "author";
	case affresco::LayerKind::Feature:
		return "feature";
	case affresco::LayerKind::Proposal:
		return "proposal";
	}
	return "author";
}

/// Whether a view shows a layer: a landed one unless it is hidden, a proposal only when shown on top.
/// @param view The view.
/// @param layer The layer.
/// @return true if it shows.
[[nodiscard]] bool showsLayer(const affresco::LayerView& view, const affresco::LayerInfo& layer) {
	if(layer.kind == affresco::LayerKind::Proposal)
		return std::ranges::find(view.shown, layer.proposal) != view.shown.end();
	return std::ranges::find(view.hidden, layer.key) == view.hidden.end();
}

/// "1 layer" or "2 layers": a count and its noun, singular or plural.
/// @param count The count.
/// @param one The noun, singular.
/// @param many The noun, plural.
/// @return The words.
[[nodiscard]] std::string counted(std::size_t count, std::string_view one, std::string_view many) {
	return std::to_string(count) + " " + std::string(count == 1u ? one : many);
}

} // namespace

affresco::Vec2 layersPanelPlace(affresco::Vec2 main, affresco::Vec2 mainSize, affresco::Vec2 panelSize,
                                std::optional<affresco::Vec2> workArea) noexcept {
	const affresco::Vec2 right{main.x + mainSize.x + layersPanelGap, main.y};
	if(!workArea || right.x + panelSize.x <= workArea->x) return right;
	const float left = main.x - layersPanelGap - panelSize.x;
	if(left < 0.0f) return right; // no room on either side: it overlaps the app on the right, as the system allows
	return {left, main.y};
}

std::string layersCornerWords(const affresco::LayerView& view) {
	std::string words;
	if(!view.hidden.empty()) words = counted(view.hidden.size(), "layer", "layers") + " hidden";
	if(!view.shown.empty()) {
		if(!words.empty()) words += ", ";
		words += counted(view.shown.size(), "proposal", "proposals") + " shown";
	}
	if(words.empty() && view.fade) words = "A layer fades";
	return words;
}

LayersWindow::LayersWindow(Layers& layers, const Layers::Link& link) : layers_(layers), link_(link) {
	link_.screen.onLayersChanged([weak = std::weak_ptr<char>(alive_), this] {
		if(weak.lock()) refresh(); // a commit landed, a proposal opened or closed
	});
	closed_ = link_.application.onWindowClosed.connect([this](affresco::Window& closed) {
		if(&closed == &link_.main) close(); // the panel closes with the app
		else if(&closed == window_) mark(); // its close button: the outlines go
	});
	pressed_ = link_.main.onLayerMarkPressed.connect([this] { layers_.open(); });
	resized_ = link_.main.onResize.connect([this](const affresco::ResizeEvent&) {
		if(isOpen() && !overlaps_.empty()) mark(); // the parts moved
	});
	mark();
}

LayersWindow::~LayersWindow() {
	link_.application.onWindowClosed.disconnect(closed_);
	link_.main.onResize.disconnect(resized_);
	link_.main.onLayerMarkPressed.disconnect(pressed_);
	link_.main.setLayerMarks({});
	opened_ = nullptr;
	if(window_ == nullptr) return;
	own_.reset(); // the screen goes before its window
	link_.application.destroyWindow(*window_);
	window_ = nullptr;
}

bool LayersWindow::open() {
	if(window_ != nullptr) {
		window_->focus(); // shown again if it was closed, and raised if it is behind the app
		refresh();
		return true;
	}
	if(link_.panel.empty()) return false;
	try {
		own_.emplace(readHostScreen(link_.panel));
		own_->setLocale(affresco::format::systemLocale());
		registerCalls();
		window_ = &own_->createWindow(link_.application, link_.main);
	} catch(const std::exception& error) {
		affresco::log(affresco::LogLevel::Warning, std::string("the Layers panel can't open: ") + error.what());
		own_.reset();
		return false;
	}
	opened_ = &*own_;
	const affresco::Vec2 mainSize{static_cast<float>(link_.main.width()), static_cast<float>(link_.main.height())};
	const affresco::Vec2 panelSize{static_cast<float>(window_->width()), static_cast<float>(window_->height())};
	window_->setPosition(layersPanelPlace(link_.main.position(), mainSize, panelSize, link_.main.workArea()));
	refresh();
	return true;
}

void LayersWindow::close() {
	if(window_ != nullptr && !window_->shouldClose()) window_->setShouldClose(true); // hidden, kept for open()
	mark();
}

bool LayersWindow::isOpen() const noexcept { return window_ != nullptr && !window_->shouldClose(); }

affresco::Screen* LayersWindow::opened() const noexcept { return opened_; }

void LayersWindow::refresh() {
	rows_ = link_.screen.layers();
	std::ranges::reverse(rows_);                                           // top first
	if(!selected_.empty() && row(selected_) == nullptr) selected_.clear(); // its layer is gone
	mark();
	push();
}

std::optional<std::string> LayersWindow::toggle(std::string_view key) {
	const affresco::LayerInfo* layer = row(key);
	std::optional<std::string> error;
	if(layer != nullptr && layer->kind == affresco::LayerKind::Proposal) {
		error = layers_.setShown(layer->proposal, !showsLayer(layers_.view(), *layer));
	} else {
		const std::vector<std::string>& hidden = layers_.view().hidden;
		error = layers_.setHidden(key, std::ranges::find(hidden, key) == hidden.end());
	}
	if(!error) refresh();
	return error;
}

void LayersWindow::select(std::string_view key) {
	if(selected_ == key) return;
	selected_ = key;
	push();
}

void LayersWindow::setToolboxLine(std::string line) {
	if(toolboxLine_ == line) return;
	toolboxLine_ = std::move(line);
	mark();
}

json LayersWindow::listing() const {
	const affresco::LayerView& view = layers_.view();
	json rows = json::array();
	for(const affresco::LayerInfo& layer : rows_) {
		const auto overlaps = std::ranges::count_if(overlaps_, [&layer](const affresco::LayerOverlap& overlap) {
			return std::ranges::find(overlap.layers, layer.key) != overlap.layers.end();
		});
		const bool fading = view.fade && view.fade->key == layer.key;
		const bool shows = showsLayer(view, layer);
		json entry = {{"key", layer.key},
		              {"label", layer.label},
		              {"kind", kindName(layer.kind)},
		              {"who", layer.kind == affresco::LayerKind::Author ? layer.key : std::string()},
		              {"commits", layer.commits},
		              {"runs", layer.runs},
		              {"hideable", layer.hideable},
		              {"why", layer.why},
		              {"proposal", layer.proposal},
		              {"newest", layer.newest},
		              {"shows", shows},
		              {"fade", fading ? view.fade->progress : (shows ? 1.0f : 0.0f)},
		              {"overlaps", overlaps}};
		rows.push_back(std::move(entry));
	}
	return {{"rows", std::move(rows)},    {"head", view.empty()},         {"hidden", view.hidden.size()},
	        {"shown", view.shown.size()}, {"overlaps", overlaps_.size()}, {"selected", selected_}};
}

void LayersWindow::registerCalls() {
	affresco::Screen& own = *own_;
	own.onCall("layers.list", [this](const std::string&) {
		listedHeads_.clear(); // the heads the panel shows from now on: Accept lands one of these, or nothing
		for(const affresco::ProposalInfo& proposal : link_.screen.proposals())
			listedHeads_.emplace_back(proposal.id, proposal.head);
		return listing().dump(-1, ' ', false, json::error_handler_t::replace);
	});
	own.onCall("layers.select", [this](const std::string& text) {
		selected_ = textOf(argumentsOf(text), "key"); // the panel's own arrows: it shows the row already
		return json::object().dump();
	});
	own.onCall("layers.toggle",
	           [this](const std::string& text) { return answer(toggle(textOf(argumentsOf(text), "key"))); });
	own.onCall("layers.solo",
	           [this](const std::string& text) { return answer(layers_.solo(textOf(argumentsOf(text), "key"))); });
	own.onCall("layers.fade", [this](const std::string& text) {
		const json arguments = argumentsOf(text);
		const double progress = std::clamp(numberOf(arguments, "progress").value_or(1.0), 0.0, 1.0);
		return layers_.fade(textOf(arguments, "key"), static_cast<float>(progress))
		           ? json::object().dump()
				   : errorAnswer("this layer can't be faded");
	});
	own.onCall("layers.endFade", [this](const std::string&) {
		layers_.endFade();
		refresh();
		return json::object().dump();
	});
	own.onCall("layers.accept", [this](const std::string& text) {
		const std::optional<double> id = numberOf(argumentsOf(text), "proposal");
		const auto listed =
		    id ? std::ranges::find(listedHeads_, static_cast<int>(*id), &ListedHead::first) : listedHeads_.end();
		return answer(listed != listedHeads_.end() ? layers_.accept(listed->first, listed->second)
		                                           : std::optional<std::string>("no such proposal"));
	});
	own.onCall("layers.reject", [this](const std::string& text) {
		const std::optional<double> id = numberOf(argumentsOf(text), "proposal");
		return answer(id ? layers_.reject(static_cast<int>(*id)) : std::optional<std::string>("no such proposal"));
	});
	own.onCall("layers.keep", [this](const std::string&) { return answer(layers_.keep()); });
	own.onCall("layers.showAll", [this](const std::string&) {
		layers_.showAll();
		refresh();
		return json::object().dump();
	});
	own.onCall("layers.explode", [this](const std::string&) {
		return layers_.explode() ? json::object().dump() : errorAnswer("the layers can't be shown apart");
	});
	own.onCall("layers.close", [this](const std::string&) {
		close(); // hides the window, so it is safe from its own screen's call
		return json::object().dump();
	});
}

void LayersWindow::mark() {
	const affresco::LayerView& view = layers_.view();
	overlaps_.clear();
	affresco::LayerMarks marks;
	marks.toolbox = toolboxLine_;
	if(!view.empty()) {
		marks.corner = layersCornerWords(view);
		if(isOpen()) { // the overlaps cost a composition: only while the panel shows them
			affresco::LayerComposition composition = link_.screen.versions().composeLayers(view);
			if(!composition.error) overlaps_ = std::move(composition.overlaps);
		}
	}
	for(const affresco::LayerOverlap& overlap : overlaps_) {
		if(!overlap.address.starts_with('#')) continue; // a part without an id has no place to outline
		if(const affresco::Panel* part = link_.screen.find(std::string_view(overlap.address).substr(1)))
			marks.overlaps.push_back(part->screenBounds());
	}
	link_.main.setLayerMarks(marks);
}

void LayersWindow::push() {
	if(window_ == nullptr || pushing_) return;
	pushing_ = true;
	window_->defer([weak = std::weak_ptr<char>(alive_), this] {
		if(!weak.lock()) return;
		pushing_ = false;
		if(own_ && window_ != nullptr) own_->runAction("layers.refresh", window_->root());
	});
}

const affresco::LayerInfo* LayersWindow::row(std::string_view key) const noexcept {
	const auto found = std::ranges::find(rows_, key, &affresco::LayerInfo::key);
	return found != rows_.end() ? &*found : nullptr;
}

} // namespace host
