/// @file
/// The "layers" workloads: what the person's view of an app's history as layers costs. The layers of a 10,000-commit
/// Kanban history listed; an agent's layer of three runs, 1,000 commits deep, hidden on the Kanban board, its document
/// composed and the board updated and laid out; a drag frame of that layer's fade beside a frame of Morph's own for
/// the same change; and an ordinary update with the empty view, after a layer was hidden and shown again, beside the
/// same update on a twin never viewed. Each history's commits are the person's, an agent's and the template's own
/// renames, through the public version control. Registered in screenGroups().

#include "Bench.hpp"

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/vcs/Repository.hpp>

#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace affresco::bench {

namespace {

/// Commits in the listed history.
constexpr int listedCommits = 10'000;
/// Commits in the history whose agent layer is toggled and faded.
constexpr int deepCommits = 1'000;
/// Commits in the histories the empty view is measured on: enough for an agent layer to hide.
constexpr int shallowCommits = 30;

/// The Kanban board's folder, in JSON.
/// @param context The context.
/// @return It.
std::filesystem::path flowFolder(const Context& context) { return context.examples() / "flow" / "json"; }

/// A small commit by the template's own author: the logo's text, a different one each time.
/// @param number Which one.
/// @return The revision.
json rename(int number) {
	return {{"author", "bench"},
	        {"message", "Rename the logo"},
	        {"set", {{"#logo/text", "Flow " + std::to_string(number)}}}};
}

/// The commit a history has at a place: an agent's in three runs of ten (at a tenth, half and nine tenths of it), the
/// person's every seventh, the template's own rename otherwise.
/// @param number Its place, from 0.
/// @param commits How many the history has.
/// @return The revision.
json commitAt(int number, int commits) {
	for(const int start : {commits / 10, commits / 2, commits * 9 / 10})
		if(number >= start && number < start + 10)
			return {{"author", "agent"},
			        {"message", "Recolour the logo"},
			        {"set", {{"#logo/textColor", number % 2 == 0 ? "#d946ef" : "#0ea5e9"}}}};
	if(number % 7 == 0)
		return {{"author", "user"},
		        {"message", "Rename the search"},
		        {"set", {{"#search/placeholder", "Search " + std::to_string(number)}}}};
	return rename(number);
}

/// Commits a history's revisions on a version control.
/// @param versions The version control.
/// @param commits How many.
/// @throws std::runtime_error If one is refused.
void commitHistory(VersionControl& versions, int commits) {
	for(int i = 0; i < commits; ++i)
		if(const std::optional<std::string> error = versions.commit(commitAt(i, commits)))
			throw std::runtime_error("layers: " + *error);
}

/// The agent's layer: the one of three runs.
/// @param screen The screen.
/// @return Its key.
/// @throws std::logic_error If there is none, so that a workload never measures a view that hides nothing.
std::string agentLayer(const Screen& screen) {
	for(const LayerInfo& layer : screen.layers())
		if(layer.kind == LayerKind::Author && layer.hideable && layer.runs == 3u) return layer.key;
	throw std::logic_error("layers: no hideable layer of 3 runs (" + std::to_string(screen.layers().size()) +
	                       " layers)");
}

/// A view that hides one layer.
/// @param key The layer.
/// @return The view.
LayerView hiding(const std::string& key) {
	LayerView view;
	view.hidden.push_back(key);
	return view;
}

/// Shows a view, laid out, its morph settled.
/// @param loaded The app.
/// @param view The view.
/// @throws std::logic_error If it is refused.
void showView(const LoadedScreen& loaded, LayerView view) {
	if(const std::optional<std::string> error = loaded.screen.setLayerView(std::move(view)))
		throw std::logic_error("layers: view refused: " + *error);
	runQueuedUpdates(loaded.window);
	layOut(loaded.window);
	loaded.window.morph().settle();
}

/// Loads the Kanban board with a history, drawn once.
/// @param context The context.
/// @param commits How many commits its history has.
/// @return It.
LoadedScreen board(Context& context, int commits) {
	const LoadedScreen loaded = context.load(appDocument(flowFolder(context)), flowFolder(context));
	commitHistory(loaded.screen.versions(), commits);
	runQueuedUpdates(loaded.window);
	layOut(loaded.window);
	loaded.window.render();
	return loaded;
}

/// The percentage by which one result's field is over another's.
/// @param result The result.
/// @param base The result compared with.
/// @param field E.g. "value".
/// @return The percentage, or 0 if the base has none.
double percentOver(const json& result, const json& base, const char* field) {
	const double baseValue = base.value(field, 0.0);
	return baseValue > 0.0 ? (result.value(field, 0.0) / baseValue - 1.0) * 100.0 : 0.0;
}

/// "layers/list/10000": the layers of a 10,000-commit Kanban history listed, as the Layers panel lists them after each
/// commit. Between runs, unmeasured, one more commit lands, so no run reads the last one's list.
/// @param context The context.
/// @return The workload.
Workload listWorkload(const Context& context) {
	struct Listed {
		format::Rules rules;                        ///< The format's rules.
		std::unique_ptr<vcs::Repository> history{}; ///< The history.
		int next = listedCommits;                   ///< The next rename's number.
		std::size_t layers = 0;                     ///< How many the last run listed.
	};
	const auto listed = std::make_shared<Listed>();
	listed->history = std::make_unique<vcs::Repository>(listed->rules, appDocument(flowFolder(context)));
	commitHistory(*listed->history, listedCommits);
	Workload workload{.name = "layers/list/10000", .unit = "ms", .runs = 15};
	workload.prepare = [listed] {
		if(const std::optional<std::string> error = listed->history->commit(rename(listed->next++)))
			throw std::runtime_error("layers: " + *error);
	};
	workload.step = [listed] { listed->layers = listed->history->layers().size(); };
	workload.report = [listed](json& result) {
		if(listed->layers < 3u) throw std::logic_error("layers: a 10,000-commit history lists fewer than 3 layers");
		result["layers"] = listed->layers;
	};
	return workload;
}

/// "layers/toggle/1000": the agent's layer of three runs hidden on the Kanban board, 1,000 commits deep: its document
/// composed (one three-way merge a run), the board updated and laid out, Morph's capture and plan included. Between
/// runs, unmeasured, the view goes back to main's head and one more commit lands, so no run reads the last one's
/// composition.
/// @param context The context.
/// @return The workload.
Workload toggleWorkload(Context& context) {
	const LoadedScreen loaded = board(context, deepCommits);
	// Held by pointer: the workload's functions share it, and copying a pointer never throws
	const auto view = std::make_shared<const LayerView>(hiding(agentLayer(loaded.screen)));
	const auto next = std::make_shared<int>(deepCommits);
	Workload workload{.name = "layers/toggle/1000", .unit = "ms", .runs = 15};
	workload.prepare = [loaded, next] {
		showView(loaded, {});
		if(const std::optional<std::string> error = loaded.screen.versions().commit(rename((*next)++)))
			throw std::runtime_error("layers: " + *error);
		runQueuedUpdates(loaded.window);
		layOut(loaded.window);
		loaded.window.morph().settle();
	};
	workload.step = [loaded, view] {
		static_cast<void>(loaded.screen.setLayerView(*view));
		runQueuedUpdates(loaded.window);
		layOut(loaded.window);
	};
	workload.report = [loaded, view](json& result) {
		if(loaded.screen.layerView() != *view) throw std::logic_error("layers: the toggle hid nothing");
		result["commits"] = loaded.screen.revision();
	};
	return workload;
}

/// "layers/fade/1000/morph" and "layers/fade/1000": a frame of a held morph between the board with the agent's layer
/// and without it, a step on, drawn unpresented (Morph's own frame for that change); then a drag frame of the same
/// layer's fade by the person's hand, a step on, drawn the same way. The second, which runs second, reports how much
/// longer its frame takes ("overMorph", in ms).
/// @param context The context.
/// @return The workloads.
std::vector<Workload> fadeWorkloads(Context& context) {
	const LoadedScreen held = board(context, deepCommits);
	const LoadedScreen faded = board(context, deepCommits);
	held.window.morph().setEnabled(true);
	faded.window.morph().setEnabled(true);
	const auto key = std::make_shared<const std::string>(agentLayer(faded.screen)); // shared by the steps
	if(const std::optional<std::string> error = held.screen.setLayerView(hiding(agentLayer(held.screen))))
		throw std::logic_error("layers: view refused: " + *error);
	runQueuedUpdates(held.window);
	layOut(held.window);
	held.window.morph().hold();
	if(!faded.screen.fadeLayer(*key, 0.5f)) throw std::logic_error("layers: the agent's layer can't be faded");
	faded.window.render();
	const auto progress = std::make_shared<double>(0.0);
	const auto morph = std::make_shared<json>(json::object());
	const auto advance = [progress] { // a different frame every run, never settled
		*progress = *progress >= 0.9 ? 0.1 : *progress + 0.1;
		return *progress;
	};
	Workload own{.name = "layers/fade/1000/morph", .unit = "ms", .runs = 15, .cpuTime = true};
	own.step = [advance, &window = held.window] {
		window.morph().setProgress(advance());
		detail::renderWithoutPresenting(window);
	};
	own.report = [morph](json& result) { *morph = result; };
	Workload fade{.name = "layers/fade/1000", .unit = "ms", .runs = 15, .cpuTime = true};
	fade.step = [advance, faded, key] {
		static_cast<void>(faded.screen.fadeLayer(*key, static_cast<float>(advance())));
		detail::renderWithoutPresenting(faded.window);
	};
	fade.report = [morph, faded](json& result) {
		if(!faded.screen.layerView().fade) throw std::logic_error("layers: the fade ended on its own");
		result["overMorph"] = result.value("value", 0.0) - morph->value("value", 0.0);
	};
	std::vector<Workload> workloads;
	workloads.push_back(std::move(own));
	workloads.push_back(std::move(fade));
	return workloads;
}

/// "layers/none/twin" and "layers/none": an ordinary commit on the Kanban board (the logo renamed), its update run
/// and laid out, on a board never viewed through its layers, then on one whose agent layer was hidden and shown
/// again, back on the empty view. The second, which runs second, reports how much longer it takes, as a percentage of
/// its time ("overTwin") and of its retired instructions ("overTwinInstructions", the measure that holds on a busy
/// machine). That every other workload is unchanged with no view is the other groups, compared between builds.
/// @param context The context.
/// @return The workloads.
std::vector<Workload> noneWorkloads(Context& context) {
	const LoadedScreen twin = board(context, shallowCommits);
	const LoadedScreen viewed = board(context, shallowCommits);
	showView(viewed, hiding(agentLayer(viewed.screen)));
	showView(viewed, {});
	const auto twinResult = std::make_shared<json>(json::object());
	const auto commitOn = [](const LoadedScreen& loaded, const std::shared_ptr<int>& next) {
		return [loaded, next] {
			std::string error;
			if(!loaded.screen.applyRevision(rename((*next)++).dump(), &error))
				throw std::runtime_error("layers: " + error);
			runQueuedUpdates(loaded.window);
			layOut(loaded.window);
		};
	};
	Workload base{.name = "layers/none/twin", .runs = 15};
	base.step = commitOn(twin, std::make_shared<int>(shallowCommits));
	base.report = [twinResult](json& result) { *twinResult = result; };
	Workload none{.name = "layers/none", .runs = 15};
	none.step = commitOn(viewed, std::make_shared<int>(shallowCommits));
	none.report = [twinResult, viewed](json& result) {
		if(!viewed.screen.layerView().empty()) throw std::logic_error("layers: the view isn't the empty one");
		result["overTwin"] = percentOver(result, *twinResult, "value");
		if(result.contains("retiredInstructions"))
			result["overTwinInstructions"] = percentOver(result, *twinResult, "retiredInstructions");
	};
	std::vector<Workload> workloads;
	workloads.push_back(std::move(base));
	workloads.push_back(std::move(none));
	return workloads;
}

} // namespace

std::vector<Workload> layerWorkloads(Context& context) {
	std::vector<Workload> workloads;
	workloads.push_back(listWorkload(context));
	workloads.push_back(toggleWorkload(context));
	for(Workload& workload : fadeWorkloads(context)) workloads.push_back(std::move(workload));
	for(Workload& workload : noneWorkloads(context)) workloads.push_back(std::move(workload));
	return workloads;
}

} // namespace affresco::bench
