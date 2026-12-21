/// @file
/// host::Layers: an app's view of its layers, its file (`layers.json`, read untrusted), the corner mark, "Keep it this
/// way" as one revision by the person, Accept and Reject through the review, and the calls between its panel and its
/// exploded view. Only the person's own input reaches it.

#include "Layers.hpp"

#include "Exploded.hpp"
#include "LayersWindow.hpp"
#include "PersonFiles.hpp"

#include <algorithm>
#include <format>
#include <iterator>
#include <ranges>
#include <system_error>
#include <utility>

namespace host {

namespace {

using affresco::json;
using affresco::LayerInfo;
using affresco::LayerKind;
using affresco::LayerView;
using affresco::ProposalInfo;

/// The version of the layers file this host writes and reads.
constexpr int layersFileVersion = 1;
/// The author of the person's own revisions, as the review's and the Changes window's.
constexpr std::string_view personAuthor = "user";

/// The layer a key names.
/// @param layers The app's layers.
/// @param key The key.
/// @return It, or nullptr for none.
const LayerInfo* findLayer(std::span<const LayerInfo> layers, std::string_view key) {
	const auto found = std::ranges::find(layers, key, &LayerInfo::key);
	return found == layers.end() ? nullptr : &*found;
}

/// Whether a view may hide a layer: one on main or a feature that can be hidden, never the base nor a proposal
/// (shown, not hidden).
/// @param layer The layer.
/// @return true if it may.
bool hideable(const LayerInfo& layer) {
	return layer.hideable && layer.kind != LayerKind::Base && layer.kind != LayerKind::Proposal;
}

/// The place of an open proposal in the stack, bottom first.
/// @param layers The app's layers.
/// @param proposal The proposal's id.
/// @return Its index, or std::nullopt if it isn't open.
std::optional<std::size_t> proposalPlace(std::span<const LayerInfo> layers, int proposal) {
	for(std::size_t index = 0; index < layers.size(); ++index)
		if(layers[index].kind == LayerKind::Proposal && layers[index].proposal == proposal) return index;
	return std::nullopt;
}

/// An open proposal by id.
/// @param proposals The open proposals.
/// @param id The id.
/// @return It, or nullptr for none.
const ProposalInfo* findProposal(std::span<const ProposalInfo> proposals, int id) {
	const auto found = std::ranges::find(proposals, id, &ProposalInfo::id);
	return found == proposals.end() ? nullptr : &*found;
}

/// Whether two views hide and show the same layers, whatever they fade.
/// @param first One.
/// @param second The other.
/// @return true if they do.
bool sameLayers(const LayerView& first, const LayerView& second) {
	return first.hidden == second.hidden && first.shown == second.shown;
}

/// Says "1 layer" or "2 layers".
/// @param count How many.
/// @param noun What, singular.
/// @return The words.
std::string counted(std::size_t count, std::string_view noun) {
	return std::format("{} {}{}", count, noun, count == 1 ? "" : "s");
}

} // namespace

std::filesystem::path layersFile(const std::filesystem::path& dataDirectory, const std::string& appId,
                                 const std::filesystem::path& entry) {
	return personFile(dataDirectory, appId, entry, "layers");
}

affresco::LayerView readLayersFile(std::string_view text, std::span<const affresco::LayerInfo> layers,
                                   std::span<const affresco::ProposalInfo> proposals) {
	LayerView view;
	const json parsed = json::parse(text, nullptr, false);
	if(!parsed.is_object()) return view;
	const auto version = parsed.find("version");
	if(version == parsed.end() || !version->is_number_integer() || *version != layersFileVersion) return view;
	if(const auto hidden = parsed.find("hidden"); hidden != parsed.end() && hidden->is_array())
		for(const json& key : *hidden) {
			if(view.hidden.size() >= maxLayerKeys) break;
			if(key.is_string()) view.hidden.push_back(key.get<std::string>());
		}
	if(const auto shown = parsed.find("shown"); shown != parsed.end() && shown->is_array())
		for(const json& head : *shown) {
			if(view.hidden.size() + view.shown.size() >= maxLayerKeys) break;
			if(!head.is_string() || head.get_ref<const std::string&>().empty()) continue;
			const auto found = std::ranges::find(proposals, head.get_ref<const std::string&>(), &ProposalInfo::head);
			if(found != proposals.end()) view.shown.push_back(found->id);
		}
	return keptView(std::move(view), layers);
}

std::string layersFileText(const affresco::LayerView& view, std::span<const affresco::ProposalInfo> proposals) {
	json shown = json::array();
	for(const int id : view.shown)
		if(const ProposalInfo* proposal = findProposal(proposals, id)) shown.push_back(proposal->head);
	return json{{"version", layersFileVersion}, {"hidden", view.hidden}, {"shown", std::move(shown)}}.dump(1, '\t') +
	       "\n";
}

affresco::LayerView keptView(affresco::LayerView view, std::span<const affresco::LayerInfo> layers) {
	LayerView kept;
	for(std::string& key : view.hidden) {
		const LayerInfo* layer = findLayer(layers, key);
		if(kept.hidden.size() < maxLayerKeys && layer && hideable(*layer) &&
		   std::ranges::find(kept.hidden, key) == kept.hidden.end())
			kept.hidden.push_back(std::move(key));
	}
	for(const int id : view.shown)
		if(kept.hidden.size() + kept.shown.size() < maxLayerKeys && kept.shown.size() < maxShownProposals &&
		   proposalPlace(layers, id) && std::ranges::find(kept.shown, id) == kept.shown.end())
			kept.shown.push_back(id);
	// Lowest first, as the stack holds them
	std::ranges::sort(kept.shown, {}, [&layers](int id) { return proposalPlace(layers, id).value_or(0); });
	if(view.fade && findLayer(layers, view.fade->key)) kept.fade = std::move(view.fade);
	return kept;
}

std::string cornerWords(const affresco::LayerView& view) {
	std::string words;
	if(!view.hidden.empty()) words = counted(view.hidden.size(), "layer") + " hidden";
	if(!view.shown.empty())
		words += words.empty() ? counted(view.shown.size(), "pending layer") + " shown"
		                       : std::format(", {} pending shown", view.shown.size());
	return words;
}

Layers::Layers(Link link)
    : link_(std::move(link)), panel_(std::make_unique<LayersWindow>(*this, link_)),
      exploded_(std::make_unique<Exploded>(*this, link_)) {
	// The screen's signal has no way to disconnect: the listener asks whether this is still there
	static_cast<void>(link_.screen.onLayersChanged([this, alive = std::weak_ptr<bool>(alive_)] {
		if(!alive.expired()) follow();
	}));
	pressed_ = link_.main.onLayerMarkPressed.connect([this] { open(); });
}

Layers::~Layers() {
	link_.main.onLayerMarkPressed.disconnect(pressed_);
	link_.main.setLayerMarks({});
	close();
}

void Layers::restore() {
	if(link_.file.empty()) return;
	std::error_code error;
	if(std::filesystem::symlink_status(link_.file, error).type() == std::filesystem::file_type::not_found) return;
	const std::optional<std::string> text = readPersonFile(link_.file, maxLayersFileBytes);
	if(!text) return; // refused: too large, a link, unreadable; main's head shows
	const LayerView view = readLayersFile(*text, link_.screen.layers(), link_.screen.proposals());
	if(const std::optional<std::string> refused = show(view))
		affresco::log(affresco::LogLevel::Warning, "AffrescoUI host: the layers kept can't be shown: " + *refused);
}

void Layers::open() { panel_->open(); }

void Layers::close() {
	exploded_->close();
	panel_->close();
}

bool Layers::isOpen() const noexcept { return panel_->isOpen(); }

std::optional<std::string> Layers::setHidden(std::string_view key, bool hidden) {
	const std::vector<LayerInfo> layers = link_.screen.layers();
	const LayerInfo* layer = findLayer(layers, key);
	if(!layer) return std::format("there is no layer '{}'", key);
	if(layer->kind == LayerKind::Proposal) return setShown(layer->proposal, !hidden);
	LayerView next = view();
	const auto at = std::ranges::find(next.hidden, key);
	if(hidden == (at != next.hidden.end())) return std::nullopt;
	if(!hidden) {
		next.hidden.erase(at);
		return show(std::move(next));
	}
	if(!hideable(*layer)) return layer->why.empty() ? std::format("'{}' can't be hidden", layer->label) : layer->why;
	if(next.hidden.size() + next.shown.size() >= maxLayerKeys)
		return std::format("at most {} layers can be hidden or shown at once", maxLayerKeys);
	next.hidden.emplace_back(key);
	return show(std::move(next));
}

std::optional<std::string> Layers::setShown(int proposal, bool shown) {
	const std::vector<LayerInfo> layers = link_.screen.layers();
	LayerView next = view();
	const auto at = std::ranges::find(next.shown, proposal);
	if(shown == (at != next.shown.end())) return std::nullopt;
	if(!shown) {
		next.shown.erase(at);
		return show(std::move(next));
	}
	if(!proposalPlace(layers, proposal)) return std::format("proposal {} isn't open", proposal);
	if(next.shown.size() >= maxShownProposals)
		return std::format("at most {} pending layers can be shown at once", maxShownProposals);
	if(next.hidden.size() + next.shown.size() >= maxLayerKeys)
		return std::format("at most {} layers can be hidden or shown at once", maxLayerKeys);
	next.shown.push_back(proposal);
	return show(keptView(std::move(next), layers)); // in stack order
}

std::optional<std::string> Layers::solo(std::string_view key) {
	const std::vector<LayerInfo> layers = link_.screen.layers();
	const LayerInfo* layer = findLayer(layers, key);
	if(!layer) return std::format("there is no layer '{}'", key);
	LayerView next;
	for(const LayerInfo& other : layers)
		if(other.key != key && hideable(other)) next.hidden.push_back(other.key);
	if(layer->kind == LayerKind::Proposal) next.shown.push_back(layer->proposal);
	if(next.hidden.size() + next.shown.size() > maxLayerKeys)
		return std::format("at most {} layers can be hidden or shown at once", maxLayerKeys);
	return show(std::move(next));
}

void Layers::showAll() {
	if(const std::optional<std::string> refused = show({})) // main's head is always shown
		affresco::log(affresco::LogLevel::Warning, "AffrescoUI host: every layer can't be shown: " + *refused);
}

bool Layers::fade(std::string_view key, float progress) { return link_.screen.fadeLayer(key, progress); }

void Layers::endFade() {
	const bool fading = view().fade.has_value();
	link_.screen.endFade();
	if(fading) changed(); // it settled shown or hidden
}

std::optional<std::string> Layers::keep() {
	const std::vector<LayerInfo> layers = link_.screen.layers();
	LayerView landed;
	std::string labels;
	for(const std::string& key : view().hidden) {
		const LayerInfo* layer = findLayer(layers, key);
		if(!layer || layer->kind == LayerKind::Feature) continue; // a feature isn't on main: it stays hidden
		if(!hideable(*layer))
			return layer->why.empty() ? std::format("'{}' can't be left out", layer->label) : layer->why;
		landed.hidden.push_back(key);
		labels += (labels.empty() ? "" : ", ") + layer->label;
	}
	if(landed.hidden.empty()) return "no change on main is hidden, so there is nothing to leave out";
	affresco::VersionControl& versions = link_.screen.versions();
	const affresco::LayerComposition head = versions.composeLayers({});
	if(head.error) return head.error;
	const affresco::LayerComposition without = versions.composeLayers(landed);
	if(without.error) return without.error;
	json patch = json::diff(head.document, without.document);
	if(patch.empty()) return "the hidden layers change nothing that main's head shows";
	const json revision{
	    {"author", std::string(personAuthor)}, {"message", "Leave out " + labels}, {"patch", std::move(patch)}};
	if(std::optional<std::string> refused = versions.commit(revision)) return refused;
	// Main now looks as the view did: its layers show again, the rest of the view kept
	LayerView next = view();
	std::erase_if(next.hidden, [&landed](const std::string& key) {
		return std::ranges::find(landed.hidden, key) != landed.hidden.end();
	});
	if(const std::optional<std::string> refused = show(keptView(std::move(next), link_.screen.layers())))
		affresco::log(affresco::LogLevel::Warning, "AffrescoUI host: the layers left can't be shown: " + *refused);
	return std::nullopt;
}

std::optional<std::string> Layers::accept(int proposal) {
	const std::vector<ProposalInfo> proposals = link_.screen.proposals();
	const ProposalInfo* found = findProposal(proposals, proposal);
	if(!found) return std::format("proposal {} isn't open", proposal);
	if(link_.screen.previewedProposal()) link_.screen.endPreview(); // as the review does
	std::string error;
	if(!link_.screen.acceptProposal(proposal, found->head, &error))
		return error.empty() ? std::format("proposal {} can't be accepted", proposal) : error;
	follow(); // it closed: it leaves the view
	return std::nullopt;
}

std::optional<std::string> Layers::reject(int proposal) {
	if(!findProposal(link_.screen.proposals(), proposal)) return std::format("proposal {} isn't open", proposal);
	if(link_.screen.previewedProposal()) link_.screen.endPreview(); // as the review does
	if(!link_.screen.rejectProposal(proposal)) return std::format("proposal {} isn't open", proposal);
	follow();
	return std::nullopt;
}

bool Layers::explode() {
	if(exploded_->isOpen()) {
		exploded_->close();
		return true;
	}
	return exploded_->open();
}

void Layers::select(std::string_view key) { panel_->select(key); }

void Layers::outline(std::vector<affresco::Rect> overlaps) {
	overlaps_ = std::move(overlaps);
	mark();
}

const LayerView& Layers::view() const { return link_.screen.layerView(); }

LayersWindow& Layers::panel() const noexcept { return *panel_; }

Exploded& Layers::exploded() const noexcept { return *exploded_; }

std::optional<std::string> Layers::show(LayerView next) {
	next.fade.reset(); // a fade is the slider's, never kept
	if(sameLayers(next, view()) && !view().fade) return std::nullopt;
	if(std::optional<std::string> refused = link_.screen.setLayerView(std::move(next))) return refused;
	changed();
	return std::nullopt;
}

void Layers::changed() {
	save();
	mark();
	if(panel_->isOpen()) panel_->refresh();
	onViewChanged.emit();
}

void Layers::follow() {
	LayerView next = keptView(view(), link_.screen.layers());
	if(sameLayers(next, view())) return;
	if(const std::optional<std::string> refused = show(std::move(next)))
		affresco::log(affresco::LogLevel::Warning, "AffrescoUI host: the layers left can't be shown: " + *refused);
}

void Layers::save() const {
	if(link_.file.empty()) return;
	const LayerView& shown = view();
	if(shown.hidden.empty() && shown.shown.empty()) {
		std::error_code error;
		std::filesystem::remove(link_.file, error);
		if(error) affresco::log(affresco::LogLevel::Warning, "AffrescoUI host: could not clear " + link_.file.string());
		return;
	}
	if(!writePersonFile(link_.file, layersFileText(shown, link_.screen.proposals())))
		affresco::log(affresco::LogLevel::Warning,
		              "AffrescoUI host: could not keep the layers hidden in " + link_.file.string());
}

void Layers::mark() {
	affresco::LayerMarks marks;
	marks.corner = cornerWords(view());
	marks.overlaps = overlaps_;
	if(!atHead()) marks.toolbox = std::string(pausedToolsLine);
	link_.main.setLayerMarks(marks);
}

} // namespace host
