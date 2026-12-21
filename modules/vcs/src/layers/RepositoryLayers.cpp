/// @file
/// vcs::Repository::composeLayers() (affresco/core/Layers.hpp): the document a view of the layers gives. Each hidden
/// stretch of main is taken out, newest first, by the undo's three-way merge (TakeOut.hpp), the later layers' value
/// kept at a conflict; then the shown proposals merge on top, in stack order, the upper one winning. Every conflict
/// is an overlap, named with the layers whose value stayed. A view only: nothing here commits, runs a step, touches
/// the live state or tells the observer; the empty view walks nothing and merges nothing.

#include "layers/LayerStack.hpp"

#include "layers/TakeOut.hpp"
#include "permissions/Permissions.hpp"
#include "review/Merge.hpp"
#include "revisions/Deltas.hpp"
#include "revisions/Trail.hpp"

#include <algorithm>
#include <iterator>
#include <limits>
#include <ranges>
#include <set>
#include <utility>

namespace affresco::vcs {

namespace {

/// The most layers a view hides: as many as a person's file keeps (64 keys).
constexpr std::size_t maxHiddenLayers = 64;
/// The most proposals a view shows on top: as many as one channel may keep open.
constexpr std::size_t maxShownProposals = 16;

/// Refuses a view.
/// @param why Why ("no layer 'agent'").
/// @throws DocumentError Always: "layers: <why>", as composeLayers() gives it.
[[noreturn]] void refuse(const std::string& why) { throw DocumentError("layers: " + why); }

/// Tells whether a view leaves main's head as it is here: it hides only features (the format's to compose) and
/// pending proposals (left out unless shown), and shows none.
/// @param view The view.
/// @return true if it does.
bool keepsHead(const LayerView& view) {
	return view.shown.empty() && std::ranges::all_of(view.hidden, [](const std::string& key) {
		       return key.starts_with(featureLayerPrefix) || key.starts_with(proposalLayerPrefix);
	       });
}

/// Where a part is in a document, for ordering parts as the document has them: each step's position in its list,
/// or its key's position in its object.
/// @param document The document.
/// @param pointer The part's path.
/// @return The positions; a part the document doesn't have sorts last.
std::vector<std::size_t> documentOrder(const json& document, const std::string& pointer) {
	constexpr std::size_t last = std::numeric_limits<std::size_t>::max();
	if(!pointer.starts_with('/')) return {last};
	std::vector<std::size_t> order;
	const json* value = &document;
	for(const std::string& segment : detail::segmentsOf(pointer)) {
		if(value->is_array()) {
			const long long position = detail::positionOf(segment);
			if(position < 0 || std::cmp_greater_equal(position, value->size())) return {last};
			order.push_back(static_cast<std::size_t>(position));
			value = &(*value)[static_cast<std::size_t>(position)];
		} else if(value->is_object()) {
			const auto found = value->find(segment);
			if(found == value->end()) return {last};
			order.push_back(static_cast<std::size_t>(std::distance(value->begin(), found)));
			value = &*found;
		} else {
			return {last};
		}
	}
	return order;
}

} // namespace

/// Composes one view of the layers, from main's head down: the hidden stretches taken out, then the shown proposals
/// put on top. It lives for one composeLayers() call and reads the repository only.
struct Repository::LayerStack::Composer {
	/// A conflict met on the way, before it is placed in the composed document.
	struct Met {
		std::string path{};                ///< As the merge named it ("#title/text", or a JSON Pointer).
		std::vector<std::size_t> layers{}; ///< The layers of commits whose value stayed, by position in landed.
		std::string proposal{};            ///< The shown proposal's key whose value won; "" for a hidden stretch.
		std::size_t stretchEnd = 0;        ///< For a hidden stretch: its newest commit's position.
	};

	const Repository& repository; ///< What it reads.
	const LayerStack& stack;      ///< The layers of commits.
	json document{};              ///< The document so far.
	std::vector<bool> hiddenAt{}; ///< Whether each commit of main is taken out, by position.
	std::vector<Run> stretches{}; ///< The stretches of main taken out, oldest first.
	std::vector<Met> met{};       ///< The conflicts met, in the order met.

	/// Reads which commits a view takes out.
	/// @param view The view.
	/// @throws DocumentError If it names a layer there is no such of, the base, or one that can't be hidden.
	void chooseHidden(const LayerView& view);
	/// A commit of main's document, counted when it had to be rebuilt.
	/// @param position The commit's position on main.
	/// @param storage Where a rebuilt document is kept.
	/// @return The document.
	const json& documentAt(std::size_t position, json& storage) const;
	/// Takes each hidden stretch out of the document, newest first: one three-way merge each.
	/// @throws DocumentError If a stretch would take a data model out part of the way.
	void takeOutStretches();
	/// Names the layers whose value stayed at each hidden stretch's conflict: one walk back from main's head,
	/// following every conflicted part at once (detail::Trail), as far as the oldest stretch's end.
	void traceLater();
	/// Merges the shown proposals on top, in turn: base = the proposal's base, the other side its head, its value
	/// taken at a conflict.
	/// @param shown The proposals, by id, lowest first.
	/// @throws DocumentError If one isn't open.
	void showProposals(const std::vector<int>& shown);
	/// Where a conflict is in the composed document.
	/// @param path The conflict's path, as the merge named it.
	/// @return Its JSON Pointer there, or the path as it was when the view has no such part.
	[[nodiscard]] std::string placedPath(const std::string& path) const;
	/// Puts the conflicts met into the composition: each where the composed document has it, once, in document
	/// order.
	/// @param composition The composition.
	void placeOverlaps(LayerComposition& composition) const;
};

void Repository::LayerStack::Composer::chooseHidden(const LayerView& view) {
	std::vector<bool> hiddenLayer(stack.landed.size(), false);
	for(const std::string& key : view.hidden) {
		const auto found = stack.byKey.find(key);
		if(found == stack.byKey.end()) {
			if(key.starts_with(featureLayerPrefix) || key.starts_with(proposalLayerPrefix)) continue; // see keepsHead()
			refuse("no layer '" + key + "'");
		}
		const Landed& layer = stack.landed[found->second];
		if(const std::string why = whyKept(layer); !why.empty())
			refuse(std::string("'").append(key).append("' can't be hidden: ").append(why));
		hiddenLayer[found->second] = true;
	}
	hiddenAt.assign(stack.layerAt.size(), false);
	for(std::size_t position = 1; position < stack.layerAt.size(); ++position) {
		if(!hiddenLayer[stack.layerAt[position]]) continue;
		hiddenAt[position] = true;
		// Two hidden layers' runs side by side are one stretch: one merge takes both out
		if(!stretches.empty() && stretches.back().last + 1U == position) stretches.back().last = position;
		else stretches.push_back({position, position});
	}
}

const json& Repository::LayerStack::Composer::documentAt(std::size_t position, json& storage) const {
	const json& read = repository.documentAt(repository.objects_.at(repository.main_[position]), storage);
	if(&read == &storage) ++detail::layerWorkCounts().rebuilt;
	return read;
}

void Repository::LayerStack::Composer::takeOutStretches() {
	for(const Run& stretch : stretches | std::views::reverse) {
		json afterStorage, beforeStorage; // only where the document is rebuilt
		const json& after = documentAt(stretch.last, afterStorage);
		const json& before = documentAt(stretch.first - 1U, beforeStorage);
		detail::TakenOut taken = detail::takeOut(after, document, before);
		++detail::layerWorkCounts().merges;
		if(!taken.model.empty()) // a hideable layer changed no model, so this is another layer's change kept
			refuse("revisions " + std::to_string(stretch.first) + " to " + std::to_string(stretch.last) +
			       " would take the data model '" + taken.model + "' out part of the way");
		for(const json& conflict : taken.merged.conflicts)
			met.push_back({.path = conflict["path"].get<std::string>(), .stretchEnd = stretch.last});
		document = std::move(taken.merged.merged);
	}
}

void Repository::LayerStack::Composer::traceLater() {
	const json& head = repository.mainDocument();
	std::vector<std::pair<std::size_t, detail::Trail>> trails; // a conflict met, and its trail
	std::size_t oldest = stack.layerAt.size();
	for(std::size_t i = 0; i < met.size(); ++i) {
		if(!met[i].proposal.empty()) continue;
		try {
			const std::string pointer = repository.resolvePath(head, met[i].path, "layers");
			if(!detail::locate(head, pointer)) continue; // a part later layers removed: nothing to follow
			trails.emplace_back(i, detail::Trail(head, pointer));
			oldest = std::min(oldest, met[i].stretchEnd);
		} catch(const DocumentError&) {
			continue; // a node main's head no longer has
		}
	}
	json storage;
	for(std::size_t position = stack.layerAt.size() - 1U, steps = 0;
	    position > oldest && !trails.empty() && steps < maxUndoWalk; --position, ++steps) {
		const Commit& commit = repository.objects_.at(repository.main_[position]);
		const std::vector<detail::TrailOp> ops = detail::trailOps(repository.deltaAt(commit, storage));
		std::erase_if(trails, [&](std::pair<std::size_t, detail::Trail>& traced) {
			Met& conflict = met[traced.first];
			if(position <= conflict.stretchEnd) return true;
			const detail::TrailStep step = traced.second.stepBack(ops);
			if(step != detail::TrailStep::Untouched && !hiddenAt[position])
				conflict.layers.push_back(stack.layerAt[position]);
			return step == detail::TrailStep::Replaced;
		});
	}
}

void Repository::LayerStack::Composer::showProposals(const std::vector<int>& shown) {
	MergeOptions upper;
	upper.takeProposal = [](const std::string&) { return true; };
	for(const int id : shown) {
		const auto proposal =
		    std::ranges::find_if(repository.proposals_, [id](const Proposal& open) { return open.id == id; });
		if(proposal == repository.proposals_.end()) refuse("proposal " + std::to_string(id) + " is not open");
		json baseStorage, headStorage;
		const json& base = repository.documentAt(repository.objects_.at(proposal->base), baseStorage);
		const json& head = repository.documentAt(repository.objects_.at(proposal->head), headStorage);
		detail::layerWorkCounts().rebuilt += (&base == &baseStorage ? 1U : 0U) + (&head == &headStorage ? 1U : 0U);
		MergeResult merged = detail::merge(base, document, head, upper);
		++detail::layerWorkCounts().merges;
		const std::string key = std::string(proposalLayerPrefix) + std::to_string(id);
		for(const json& conflict : merged.conflicts)
			met.push_back({.path = conflict["path"].get<std::string>(), .proposal = key});
		document = std::move(merged.merged);
	}
}

std::string Repository::LayerStack::Composer::placedPath(const std::string& path) const {
	try {
		const std::string pointer = repository.resolvePath(document, path, "layers");
		return detail::locate(document, pointer) ? pointer : path;
	} catch(const DocumentError&) {
		return path; // a node the view doesn't have: the path stays as the merge named it
	}
}

void Repository::LayerStack::Composer::placeOverlaps(LayerComposition& composition) const {
	std::vector<std::vector<std::size_t>> layersOf; // by overlap: the layers of commits, in stack order
	for(const Met& conflict : met) {
		LayerOverlap placed;
		placed.path = placedPath(conflict.path);
		if(conflict.path.starts_with('#')) placed.address = conflict.path.substr(0, conflict.path.find('/'));
		auto same = std::ranges::find_if(composition.overlaps,
		                                 [&](const LayerOverlap& overlap) { return overlap.path == placed.path; });
		if(same == composition.overlaps.end()) {
			composition.overlaps.push_back(std::move(placed));
			layersOf.emplace_back();
			same = std::prev(composition.overlaps.end());
		}
		auto& layers = layersOf[static_cast<std::size_t>(std::distance(composition.overlaps.begin(), same))];
		if(!conflict.proposal.empty()) { // the upper proposal's value is the one that stays there now
			layers.clear();
			same->layers = {conflict.proposal};
			continue;
		}
		layers.insert(layers.end(), conflict.layers.begin(), conflict.layers.end());
	}
	for(std::size_t i = 0; i < composition.overlaps.size(); ++i) {
		std::vector<std::size_t>& layers = layersOf[i];
		if(layers.empty()) continue;
		std::ranges::sort(layers);
		const auto [from, to] = std::ranges::unique(layers);
		layers.erase(from, to);
		composition.overlaps[i].layers.clear();
		for(const std::size_t layer : layers) composition.overlaps[i].layers.push_back(stack.landed[layer].info.key);
	}
	std::ranges::stable_sort(composition.overlaps, {},
	                         [this](const LayerOverlap& overlap) { return documentOrder(document, overlap.path); });
}

LayerComposition Repository::LayerStack::compose(const Repository& repository, const LayerView& view) {
	std::vector<std::string> branches;
	for(const int id : view.shown)
		for(const Proposal& open : repository.proposals_)
			if(open.id == id) branches.insert(branches.end(), {open.base, open.head});
	if(composed && composed->head == repository.main_.back() && composed->hidden == view.hidden &&
	   composed->shown == view.shown && composed->branches == branches)
		return composed->composition;

	if(std::set<int>(view.shown.begin(), view.shown.end()).size() != view.shown.size())
		refuse("a proposal is shown twice");
	Composer composer{.repository = repository, .stack = *this, .document = repository.mainDocument()};
	composer.chooseHidden(view);
	composer.takeOutStretches();
	composer.traceLater();
	composer.showProposals(view.shown);
	LayerComposition composition;
	composer.placeOverlaps(composition);
	for(std::size_t position = 1; position < composer.hiddenAt.size(); ++position)
		if(composer.hiddenAt[position]) composition.hiddenCommits.push_back(repository.main_[position]);
	composition.document = std::move(composer.document);
	++detail::layerWorkCounts().composed;
	composed = Composed{.head = repository.main_.back(),
	                    .hidden = view.hidden,
	                    .shown = view.shown,
	                    .branches = std::move(branches),
	                    .composition = composition};
	return composition;
}

LayerComposition Repository::composeLayers(const LayerView& view) const {
	LayerComposition composition;
	if(keepsHead(view)) { // nothing walked, nothing merged
		composition.document = mainDocument();
		return composition;
	}
	if(view.hidden.size() > maxHiddenLayers) {
		composition.error = "layers: a view hides at most " + std::to_string(maxHiddenLayers) + " layers";
		return composition;
	}
	if(view.shown.size() > maxShownProposals) {
		composition.error = "layers: a view shows at most " + std::to_string(maxShownProposals) + " proposals";
		return composition;
	}
	try {
		return LayerStack::followed(*this).compose(*this, view);
	} catch(const DocumentError& error) {
		composition.error = error.what();
		return composition;
	}
}

} // namespace affresco::vcs
