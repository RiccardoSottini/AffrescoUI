/// @file
/// format::ComposedVersions.

#include "ComposedVersions.hpp"
#include "Composition.hpp"
#include "FormSection.hpp"
#include "LensNodes.hpp"

#include <cstddef>
#include <utility>

namespace affresco::format {

ComposedVersions::ComposedVersions(VersionControl& inner) : inner_(inner) {
	forwarded_ = {inner_.onDecision.connect([this](const Decision& decision) { onDecision(decision); }),
	              inner_.onCommit.connect([this](const CommitInfo& commit) { onCommit(commit); }),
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

void ComposedVersions::proposalsChanged() {
	if(observer_) observer_->proposalsChanged();
}

// The rules refuse a revision whose features don't fit, so the problems here are only ever of a document loaded
// from disk: its features that don't fit are left out, and the checker's findings say why
void ComposedVersions::recompose() {
	composing_ = needsComposition(inner_.document());
	merged_.clear();
	if(!composing_) {
		composed_ = json();
	} else {
		Composition composition = compose(inner_.document());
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
	const bool shown = inner_.previewing().has_value() || inner_.previewedCommit().has_value();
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
		const json::json_pointer at(address);
		const json& parent = lensed.at(at.parent_pointer().parent_pointer());
		// A collection written out node by node: the lens takes the first one's place, and the others build nothing
		const std::size_t run = node->contains("repeat") ? 0U : writtenCount(unlensed(), address);
		*node = lensReplacement(*node, use, parent, run != 0U);
		if(run !=
		   0U) { // a run lies in a list of children, so its address ends in an index (a screen's own node doesn't)
			json& children = lensed.at(at.parent_pointer());
			const std::size_t first = std::stoul(at.back());
			for(std::size_t i = first + 1U; i < first + run && i < children.size(); ++i) children[i] = lensSkipped();
		}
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
