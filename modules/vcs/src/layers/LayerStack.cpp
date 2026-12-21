/// @file
/// vcs::Repository::layers() and the walk behind it (LayerStack.hpp): main's commits grouped by author (L2), the
/// person's gestures apart from their other commits, a merge counted as its proposal's author and an undo joining
/// what it undid; each layer's runs on main, and whether one of them changed a data model; then the installed
/// features and the open proposals on top. Listing reads the commits' deltas, never a rebuilt document.

#include "layers/LayerStack.hpp"

#include "permissions/Permissions.hpp"
#include "revisions/Deltas.hpp"

#include <affresco/core/FeatureOrigin.hpp>

#include <cctype>
#include <memory>
#include <utility>

namespace affresco::vcs {

namespace {

/// What the person reads for an author's layer: "Agent changes", "Studio changes (anna)", "Plugin lint changes".
/// @param author The author's full name ("agent", "studio/anna", "plugin:lint").
/// @return The label.
std::string authorLabel(std::string_view author) {
	const std::string channel = detail::channelOf(author);
	std::string label = channel.empty() ? std::string("Unnamed") : channel;
	for(char& c : label)
		if(c == ':') c = ' ';
	label.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(label.front())));
	label += " changes";
	if(author.size() > channel.size() + 1U) label += " (" + std::string(author.substr(channel.size() + 1U)) + ")";
	return label;
}

/// The key of the person's gestures' layer: gesturesLayerPrefix and the person's channel.
/// @return It.
std::string_view gesturesKey() {
	static const std::string key = std::string(gesturesLayerPrefix).append(Repository::personChannel);
	return key;
}

/// Finds a data model an operation of a delta changes.
/// @param op The operation.
/// @return The model's name, "" for the models as a whole, or std::nullopt if it changes none.
std::optional<std::string> modelChanged(const json& op) {
	static const std::string none;
	const auto found = op.find("path");
	const std::string& path = found != op.end() && found->is_string() ? found->get_ref<const std::string&>() : none;
	if(path.empty()) // the whole document replaced: its models changed if either side has some
		return op.contains("value") && op["value"].is_object() && op["value"].contains("models")
		           ? std::optional<std::string>("")
				   : std::nullopt;
	if(!path.starts_with("/models")) return std::nullopt;
	try {
		const std::vector<std::string> segments = detail::segmentsOf(path);
		if(segments.empty() || segments.front() != "models") return std::nullopt;
		return segments.size() > 1U ? segments[1] : std::string();
	} catch(const DocumentError&) {
		return std::string(); // a path no delta writes: counted as a change to the models, to stay on the safe side
	}
}

} // namespace

// Test-only counts, like the undo's hook (history/UndoCheck.hpp): no document, revision or peer reads them
testing::LayerWork& detail::layerWorkCounts() noexcept {
	static testing::LayerWork counts;
	return counts;
}

testing::LayerWork testing::layerWork() noexcept { return detail::layerWorkCounts(); }

void testing::clearLayerWork() noexcept { detail::layerWorkCounts() = {}; }

void Repository::LayerStackDeleter::operator()(LayerStack* stack) const noexcept { delete stack; }

Repository::LayerStack& Repository::LayerStack::followed(const Repository& repository) {
	if(!repository.layerStack_) repository.layerStack_.reset(std::make_unique<LayerStack>().release());
	repository.layerStack_->follow(repository);
	return *repository.layerStack_;
}

void Repository::LayerStack::follow(const Repository& repository) {
	const std::vector<std::string>& main = repository.main_;
	// An id names its parents, so the same id at the same place means the same main up to there
	if(!layerAt.empty() && (layerAt.size() > main.size() || main[layerAt.size() - 1U] != walked)) *this = {};
	for(std::size_t position = layerAt.size(); position < main.size(); ++position) step(repository, position);
	walked = main.back();
}

void Repository::LayerStack::step(const Repository& repository, std::size_t position) {
	const Commit& commit = repository.objects_.at(repository.main_[position]);
	const std::size_t index = layerOf(repository, commit);
	Landed& layer = landed[index];
	if(layer.runs.empty() || layerAt.back() != index) layer.runs.push_back({position, position});
	layer.runs.back().last = position;
	layerAt.push_back(index);
	++layer.commits;
	layer.newest = position;
	++detail::layerWorkCounts().walked;
	if(position == 0 || layer.modelChange != 0) return;
	json storage;
	for(const json& op : repository.deltaAt(commit, storage))
		if(std::optional<std::string> model = modelChanged(op)) {
			layer.modelChange = position;
			layer.modelRun = layer.runs.size() - 1U;
			layer.model = std::move(*model);
			return;
		}
}

std::size_t Repository::LayerStack::layerOf(const Repository& repository, const Commit& commit) {
	// An undo joins the layer of the commit it undid, so hiding a change hides its undo with it
	if(commit.undo.is_object() && commit.undo.contains("of") && commit.undo["of"].is_string())
		if(const auto undone = repository.objects_.find(commit.undo["of"].get<std::string>());
		   undone != repository.objects_.end() && std::cmp_less(undone->second.number, layerAt.size()) &&
		   repository.main_[static_cast<std::size_t>(undone->second.number)] == undone->first)
			return layerAt[static_cast<std::size_t>(undone->second.number)];

	// The key first, read off the commit without a copy: a layer met before needs nothing more
	const std::string_view author = commit.author;
	const bool person = author.substr(0, author.find('/')) == personChannel;
	const std::string_view key = commit.parents.empty() ? baseLayerKey
	                             : !person              ? author
	                             : commit.gesture       ? gesturesKey()
	                                                    : personChannel;
	if(const auto found = byKey.find(key); found != byKey.end()) return found->second;

	LayerInfo info;
	if(commit.parents.empty()) {
		info = {.key = std::string(baseLayerKey), .label = "As loaded", .kind = LayerKind::Base};
		info.hideable = false;
		info.why = "it is the app as loaded";
	} else if(!person) {
		info = {.key = commit.author, .label = authorLabel(commit.author), .kind = LayerKind::Author};
	} else if(commit.gesture) {
		info = {.key = std::string(gesturesKey()), .label = "Your tweaks", .kind = LayerKind::Gestures};
	} else {
		info = {.key = std::string(personChannel), .label = "Your changes", .kind = LayerKind::Person};
	}
	byKey.emplace(info.key, landed.size());
	landed.push_back({.info = std::move(info)});
	return landed.size() - 1U;
}

std::string Repository::LayerStack::whyKept(const Landed& layer) {
	if(layer.info.kind == LayerKind::Base) return layer.info.why;
	if(layer.modelChange == 0) return {};
	const std::string model = layer.model.empty() ? "the data models" : "the data model '" + layer.model + "'";
	const Run& run = layer.runs[layer.modelRun];
	std::string why = "revision " + std::to_string(layer.modelChange);
	if(run.first != run.last) // a model blocks the whole layer: say which of its runs holds it
		why += ", in its run of revisions " + std::to_string(run.first) + " to " + std::to_string(run.last) + ",";
	return why + " changed " + model;
}

std::vector<LayerInfo> Repository::LayerStack::listLanded(const Repository& repository) const {
	std::vector<LayerInfo> listed;
	listed.reserve(landed.size() + repository.proposals_.size());
	for(const Landed& layer : landed) {
		LayerInfo& info = listed.emplace_back(layer.info);
		info.commits = layer.commits;
		info.runs = layer.runs.size();
		info.why = whyKept(layer);
		info.hideable = info.why.empty();
		info.newest = repository.objects_.at(repository.main_[layer.newest]).time;
	}
	return listed;
}

std::vector<LayerInfo> Repository::layers() const {
	const LayerStack& stack = LayerStack::followed(*this);
	std::vector<LayerInfo> listed = stack.listLanded(*this);

	// Each installed feature, as the document says (its record), composed in by the format: hidden as a view (l5c)
	const json& document = mainDocument();
	if(const auto records = document.find("features"); records != document.end() && records->is_object())
		for(const auto& [name, record] : records->items()) {
			std::string key = std::string(featureLayerPrefix) + name;
			if(!installedFeature(document, name) || stack.byKey.contains(key)) continue;
			LayerInfo& info = listed.emplace_back();
			info = {.key = std::move(key), .label = name, .kind = LayerKind::Feature};
			if(record.is_object() && record.contains("installed") && record["installed"].is_string())
				info.newest = record["installed"].get<std::string>();
		}
	for(const Proposal& proposal : proposals_) {
		LayerInfo& info = listed.emplace_back();
		info = {.key = std::string(proposalLayerPrefix) + std::to_string(proposal.id),
		        .label = proposal.message + " (pending)",
		        .kind = LayerKind::Proposal,
		        .commits = proposal.commits};
		info.proposal = proposal.id;
		info.newest = objects_.at(proposal.head).time;
	}
	return listed;
}

} // namespace affresco::vcs
