/// @file
/// format::ComposedVersions.

#include "ComposedVersions.hpp"
#include "Composition.hpp"
#include "FormSection.hpp"
#include "LensNodes.hpp"
#include "rules/ProgramRules.hpp"

#include "affresco/core/Log.hpp"
#include <affresco/lisp/Document.hpp>

#include <algorithm>
#include <cstddef>
#include <exception>
#include <utility>

namespace affresco::format {

ComposedVersions::ComposedVersions(VersionControl& inner) : inner_(inner) {
	forwarded_ = {inner_.onDecision.connect([this](const Decision& decision) { onDecision(decision); }),
	              inner_.onCommit.connect([this](const CommitInfo& commit) {
		              onCommit(commit);
		              if(layersChanged_) layersChanged_();
	              }),
	              inner_.onReviewChanged.connect([this] { onReviewChanged(); })};
	recompose();
	static_cast<void>(syncState());
	inner_.setObserver(this);
}

ComposedVersions::~ComposedVersions() {
	inner_.setObserver(nullptr);
	inner_.onDecision.disconnect(forwarded_[0]);
	inner_.onCommit.disconnect(forwarded_[1]);
	inner_.onReviewChanged.disconnect(forwarded_[2]);
}

const json& ComposedVersions::document() const { return lensed_.is_null() ? unlensed() : lensed_; }

json ComposedVersions::setLenses(std::map<std::string, json, std::less<>> lenses) {
	json before = std::move(lensed_); // its values stay where they were: what was compiled for them still points there
	lenses_ = std::move(lenses);
	// A collection is known as it was first given: one a preview hides keeps the identity it had in the person's own
	std::erase_if(identities_, [&](const auto& known) { return !lenses_.contains(known.first); });
	for(const auto& [address, use] : lenses_)
		if(!identities_.contains(address))
			if(const json* node = lensTarget(unlensed(), address))
				identities_.emplace(address, collectionIdentity(*node));
	relens();
	return before;
}

json ComposedVersions::setForm(std::string form) {
	json before = std::move(lensed_); // as setLenses(): what was compiled for its values still points there
	form_ = std::move(form);
	relens();
	return before;
}

// A toggle is built as a revision is: the observer reads everything again, and what moved flies with Morph
std::optional<std::string> ComposedVersions::setLayerView(LayerView view) {
	const auto withoutFade = [](LayerView each) {
		each.fade.reset();
		return each;
	};
	if(withoutFade(view) == withoutFade(layerView_)) { // only the fade moved: the documents were built when it started
		layerView_ = std::move(view);
		return std::nullopt;
	}
	Layering layers = layering(view, true);
	if(layers.error) return layers.error;
	const bool before = layered();
	std::optional<LayerFade> fade = std::move(view.fade);
	layerView_ = std::move(layers.view);
	layerView_.fade = std::move(fade);
	recompose(std::move(layers));
	if(observer_ && (before || layered())) observer_->documentChanged();
	return std::nullopt;
}

void ComposedVersions::setLayersDrawn(bool drawn) {
	if(layersDrawn_ == drawn) return;
	layersDrawn_ = drawn;
	const bool before = layered();
	recompose();
	if(observer_ && (before || layered())) observer_->documentChanged();
}

// The models stay main's: the records are the live state, and following other models would change it
ComposedVersions::Layering ComposedVersions::layering(const LayerView& view, bool strict) const {
	Layering layers;
	if(view.hidden.empty() && view.shown.empty()) return layers; // main's head: nothing listed, nothing merged
	if(!layersDrawn_ || inner_.previewing() || inner_.previewedCommit()) { // a preview steps aside, the view kept
		layers.view = view;
		return layers;
	}
	const std::vector<LayerInfo> known = inner_.layers();
	LayerView asked = keepHidden(view, known, strict, layers);
	for(const int id : view.shown) {
		const bool open = std::ranges::any_of(
		    known, [id](const LayerInfo& layer) { return layer.kind == LayerKind::Proposal && layer.proposal == id; });
		if(!open || std::ranges::find(layers.view.shown, id) != layers.view.shown.end()) continue;
		layers.view.shown.push_back(id);
		asked.shown.push_back(id);
	}
	if(!layers.error && (!asked.hidden.empty() || !asked.shown.empty())) buildLayers(asked, layers);
	return layers;
}

// A layer the person can't hide is refused when they ask, and only left out once a revision made it so (it can't be
// undone then)
LayerView ComposedVersions::keepHidden(const LayerView& view, const std::vector<LayerInfo>& known, bool strict,
                                       Layering& layers) {
	LayerView asked; // what composeLayers() takes: the features hidden are composition's to leave out
	for(const std::string& key : view.hidden) {
		const auto found = std::ranges::find(known, key, &LayerInfo::key);
		if(found == known.end() || found->kind == LayerKind::Proposal) continue; // a proposal is hidden unless shown
		if(!found->hideable || found->kind == LayerKind::Base) {
			if(strict) layers.error = found->why.empty() ? "\"" + key + "\" can't be hidden" : found->why;
			continue;
		}
		if(std::ranges::find(layers.view.hidden, key) != layers.view.hidden.end()) continue;
		layers.view.hidden.push_back(key);
		if(key.starts_with(featureLayerPrefix)) layers.leftOut.insert(key.substr(featureLayerPrefix.size()));
		else asked.hidden.push_back(key);
	}
	return asked;
}

void ComposedVersions::buildLayers(const LayerView& asked, Layering& layers) const {
	LayerComposition composed = inner_.composeLayers(asked);
	if(composed.error) {
		layers.error = std::move(composed.error);
		return;
	}
	try {
		if(lisp::hasProgram(composed.document)) layers.document = *builtTree(composed.document);
		else layers.document = std::move(composed.document);
	} catch(const std::exception& error) {
		layers.error = error.what();
		return;
	}
	const json& main = inner_.document();
	if(const auto models = main.find("models"); models != main.end()) layers.document["models"] = *models;
	else layers.document.erase("models");
}

std::optional<json> ComposedVersions::documentAt(std::string_view revision) const {
	std::optional<json> document = inner_.documentAt(revision);
	if(!document || !needsComposition(*document)) return document;
	return compose(*document).screen; // a feature that doesn't fit is left out, as recompose() leaves it
}

void ComposedVersions::documentChanged() {
	recompose();
	static_cast<void>(syncState());
	if(observer_) observer_->documentChanged();
}

void ComposedVersions::documentChangedWith(const DocumentChange& change) {
	if(change.everything || !change.before) {
		documentChanged();
		return;
	}
	if((!lenses_.empty() || !form_.empty()) && !change.document.empty()) { // they replace nodes: all is built again
		documentChanged();
		return;
	}
	DocumentChange passed = change;
	json composedBefore;                                     // what the observer saw, while it compares
	if(change.document.empty()) passed.before = &document(); // the same object: nothing to compose again
	else {
		const bool wasComposing = composing_;
		composedBefore = std::move(composed_);
		recompose();
		if(wasComposing || composing_) passed = DocumentChange{}; // everything
		passed.before = wasComposing ? &composedBefore : change.before;
	}
	const std::vector<std::string> features = syncState();
	passed.state.insert(passed.state.end(), features.begin(), features.end());
	if(observer_) observer_->documentChangedWith(passed);
}

// A shown proposal that closed (accepted or rejected) goes from the view: rejecting one changes no document, so the
// view is built again here
void ComposedVersions::proposalsChanged() {
	if(!layerView_.shown.empty()) {
		const std::vector<ProposalInfo> open = inner_.proposals();
		if(!std::ranges::all_of(layerView_.shown,
		                        [&open](int id) { return std::ranges::contains(open, id, &ProposalInfo::id); })) {
			const bool before = layered();
			recompose();
			if(observer_ && (before || layered())) observer_->documentChanged();
		}
	}
	if(observer_) observer_->proposalsChanged();
	if(layersChanged_) layersChanged_();
}

// The view follows main: each new head is shown through it, a layer that went away (a proposal accepted) left out
void ComposedVersions::recompose() {
	Layering layers = layering(layerView_, false);
	if(layers.error) { // the layers don't compose on this head: main's head is shown, the features hidden still hidden
		affresco::log(LogLevel::Warning, "AffrescoUI layers: the view can't be shown: " + *layers.error);
		layers.document = json();
	} else {
		layerView_.shown = layers.view.shown; // only the proposals still open, so the view never names a closed one
	}
	recompose(std::move(layers));
}

// The rules refuse a revision whose features don't fit, so the problems here are only ever of a document loaded
// from disk: its features that don't fit are left out, and the checker's findings say why
void ComposedVersions::recompose(Layering layers) {
	layered_ = std::move(layers.document);
	leftOut_ = std::move(layers.leftOut);
	const json& source = layered_.is_null() ? inner_.document() : layered_;
	const bool composes = needsComposition(source);
	composing_ = composes || layered();
	merged_.clear();
	if(!composing_) {
		composed_ = json();
	} else if(!composes) {
		composed_ = source;
	} else {
		Composition composition = compose(source, leftOut_);
		composed_ = std::move(composition.screen);
		merged_ = std::move(composition.merged);
	}
	relens();
}

// A lens follows its collection through the person's own changes, and a lens whose collection went away goes too:
// the person sees the collection's new place as written, never another list through their lens. A preview is not the
// person's document: it only hides a lens that doesn't fit, so ending it (or a scrub back) shows the lens again. The
// form shown then takes the place of "root", with the lenses on its own collections
void ComposedVersions::relens() {
	lensed_ = json();
	if(lenses_.empty() && form_.empty()) return;
	// Through a view of the layers too: a collection a hidden layer took out or moved comes back with it, so its lens
	// keeps its address and waits, not drawn
	const bool shown = inner_.previewing().has_value() || inner_.previewedCommit().has_value() || layered();
	using Moves = std::vector<std::pair<std::string, std::string>>;
	const Moves moved = shown ? Moves{} : refind();
	lensed_ = withLenses();
	if(!form_.empty()) { // after the lenses: a lens on a form's own collection is on its node
		const bool lensed = !lensed_.is_null();
		if(!lensed) lensed_ = unlensed();
		if(const json* node = formNode(lensed_, form_)) lensed_["root"] = json(*node);
		else {
			form_.clear();
			if(!lensed) lensed_ = json();
		}
	}
	if(lensMoved_)
		for(const auto& [from, to] : moved) lensMoved_(from, to);
}

json ComposedVersions::withLenses() const {
	json lensed = unlensed();
	bool on = false;
	for(const auto& [address, use] : lenses_) {
		const auto known = identities_.find(address);
		if(known == identities_.end() || !isCollection(lensTarget(unlensed(), address), known->second)) continue;
		json* node = lensTarget(lensed, address);
		if(!node) continue; // inside the place of a lens put on before it
		const json::json_pointer holder = json::json_pointer(address).parent_pointer().parent_pointer();
		const json& parent = lensed.at(holder);
		*node = lensReplacement(*node, use, parent.is_object() ? parent.value("type", "") : "");
		on = true;
	}
	if(!on) return json();
	return lensed;
}

std::vector<std::pair<std::string, std::string>> ComposedVersions::refind() {
	std::vector<std::pair<std::string, std::string>> moved;
	for(const auto& lens : lenses_) {
		const std::string& address = lens.first;
		const auto known = identities_.find(address);
		if(known == identities_.end()) moved.emplace_back(address, std::string()); // never was a collection
		else if(!isCollection(lensTarget(unlensed(), address), known->second))
			moved.emplace_back(address, findCollection(unlensed(), known->second));
	}
	using Lens = decltype(lenses_)::node_type;
	using Identity = decltype(identities_)::node_type;
	std::vector<std::pair<Lens, Identity>> taken; // all out first: two collections may swap places
	taken.reserve(moved.size());
	for(const auto& [from, to] : moved) taken.emplace_back(lenses_.extract(from), identities_.extract(from));
	for(std::size_t i = 0; i < moved.size(); ++i) {
		std::string& to = moved[i].second;
		auto& [lens, identity] = taken[i];
		// A collection moved where no lens can show it (another's rows, a component) is lost, as a removed one is
		if(to.empty() || lens.empty() || lenses_.contains(to) || !lensTarget(unlensed(), to)) {
			to.clear();
			continue;
		}
		lens.key() = to;
		lens.mapped() = lensUseAt(lens.mapped(), to);
		identity.key() = to;
		lenses_.insert(std::move(lens));
		identities_.insert(std::move(identity));
	}
	return moved;
}

std::vector<std::string> ComposedVersions::syncState() {
	std::vector<std::string> changed;
	json& state = inner_.state();
	if(!state.is_object()) return changed;
	const json wanted = featureStates(inner_.document());
	const auto place = [](const std::string& name) { return (json::json_pointer() / name).to_string(); };
	for(const std::string& name : featureStates_)
		if(!wanted.contains(name) && state.erase(name) > 0U) changed.push_back(place(name)); // its state goes with it
	featureStates_.clear();
	for(const auto& [name, initial] : wanted.items()) {
		if(!state.contains(name)) {
			state[name] = initial;
			changed.push_back(place(name));
		}
		featureStates_.insert(name);
	}
	return changed;
}

} // namespace affresco::format
