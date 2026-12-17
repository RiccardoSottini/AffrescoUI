/// @file
/// The "morph" workloads, on the Kanban template filled to 400 cards (the "frame/400" screen): what Morph costs when
/// it captures the window, when it moves every card in view a frame on without drawing, when it draws such a frame, and
/// what it adds to a revision (the same revision with Morph on and off). Morph records only the parts in the window, so
/// the cards scrolled out of their columns take no part.

#include "Bench.hpp"

#include "Headless.hpp"

#include <affresco/affresco.hpp>

#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace affresco::bench {

namespace {

/// The cards of the board every workload runs on: "frame/400"'s.
constexpr int cards = 400;

/// A workload's name: its kind, then the cards.
/// @param kind E.g. "morph/capture".
/// @return E.g. "morph/capture/400".
std::string named(const std::string& kind) { return kind + "/" + std::to_string(cards); }

/// Loads the 400-card board into a new hidden window, Morph on or off, and draws it once.
/// @param context The context.
/// @param morph Whether Morph is on.
/// @return The screen.
LoadedScreen board(Context& context, bool morph) {
	const std::filesystem::path folder = context.templateFolder("kanban");
	const LoadedScreen loaded = context.load(kanbanWithCards(folder, cards), folder);
	loaded.window.morph().setEnabled(morph);
	loaded.window.render();
	return loaded;
}

/// Adds what a window's morphs counted, and the draw calls of its last frame, to a workload's result.
/// @param workload The workload.
/// @param window Its window.
void reportMorph(Workload& workload, const Window& window) {
	workload.report = [&window](json& result) {
		const MorphStatistics& statistics = window.morph().statistics();
		result["captures"] = statistics.captures;
		result["morphs"] = statistics.morphs;
		result["participants"] = statistics.participants;
		result["movers"] = statistics.movers;
		result["skipped"] = statistics.skipped;
		result["drawCalls"] = detail::lastDrawCalls(window);
	};
}

/// Applies a revision to the board, then lays it out.
/// @param loaded The board.
/// @param revision The revision.
void revise(const LoadedScreen& loaded, const std::string& revision) {
	std::string error;
	if(!loaded.screen.applyRevision(revision, &error)) throw std::runtime_error(error);
	layOut(loaded.window);
}

/// Starts a morph in which every card in view moves, and holds it: a revision that opens the side panel beside the
/// board (every column, and every card in it, narrows and moves), applied and laid out. A resize would not do: Morph
/// skips a layout whose window changed size.
/// @param loaded The board, Morph on.
void holdMovingCards(const LoadedScreen& loaded) {
	const json revision = {{"author", "bench"}, {"message", "Open the side panel"}, {"set", {{"/state/peek", true}}}};
	revise(loaded, revision.dump());
	loaded.window.morph().hold();
}

/// "morph/capture/400": recording what the window shows before a change, as a revision does before it commits. Between
/// runs, unmeasured, the capture is laid out with nothing changed, which ends it without a morph (counted as skipped).
/// @param context The context.
/// @return The workload.
Workload captureWorkload(Context& context) {
	const LoadedScreen loaded = board(context, true);
	Workload workload{.name = named("morph/capture"), .runs = 15, .cpuTime = true};
	workload.prepare = [&window = loaded.window] { // the last run's capture laid out, with nothing changed: no morph
		layOut(window);
		window.morph().settle();
	};
	workload.step = [&window = loaded.window] { window.morph().capture(MorphCause::Revision); };
	reportMorph(workload, loaded.window);
	return workload;
}

/// "morph/tick/400" and "morph/frame/400": a morph in which every card in view moves, held, a step on: its
/// presentations computed, not drawn; then the same with the frame drawn, unpresented, as "frame/blink/400/drawn"
/// draws.
/// @param context The context.
/// @return The workloads.
std::vector<Workload> tickWorkloads(Context& context) {
	const LoadedScreen loaded = board(context, true);
	holdMovingCards(loaded);
	const auto progress = std::make_shared<double>(0.0);
	const auto step = [progress, &window = loaded.window] {
		*progress = *progress >= 0.9 ? 0.1 : *progress + 0.1; // a different frame every run, never settled
		window.morph().setProgress(*progress);
	};
	Workload tick{.name = named("morph/tick"), .runs = 15, .cpuTime = true};
	tick.step = step;
	reportMorph(tick, loaded.window);
	Workload frame{.name = named("morph/frame"), .runs = 15, .cpuTime = true};
	frame.step = [step, &window = loaded.window] {
		step();
		detail::renderWithoutPresenting(window);
	};
	reportMorph(frame, loaded.window);
	std::vector<Workload> workloads;
	workloads.push_back(std::move(tick));
	workloads.push_back(std::move(frame));
	return workloads;
}

/// A revision on the board, and the one that takes it back.
struct Swap {
	LoadedScreen loaded;    ///< The board.
	std::string revision{}; ///< Swaps the first two columns.
	std::string back{};     ///< Swaps them back.
	bool applied = false;   ///< Whether the last run's revision is still to be taken back.
};

/// "morph/revision/400" and "morph/revision/400/off": the canonical edit that swaps the board's first two columns
/// (tests/perf/edits, "move-card"), applied and laid out with Morph on (its capture and its plan included) and off.
/// Between runs, any morph is ended and the swap taken back, unmeasured.
/// @param context The context.
/// @param morph Whether Morph is on.
/// @return The workload.
Workload revisionWorkload(Context& context, bool morph) {
	json revision = json::parse(readFile(context.edits() / "kanban.json")).at("move-card");
	revision["author"] = "bench";
	const json back = {{"author", "bench"},
	                   {"message", "Swap them back"},
	                   {"move", {{"/state/lanes/launch/0", "/state/lanes/launch/1"}}}};
	const auto swap = std::make_shared<Swap>(Swap{board(context, morph), revision.dump(), back.dump()});
	Workload workload{.name = named("morph/revision") + (morph ? "" : "/off"), .runs = 15};
	workload.prepare = [swap] {
		swap->loaded.window.morph().settle();
		if(swap->applied) revise(swap->loaded, swap->back);
		swap->loaded.window.morph().settle();
		swap->applied = false;
	};
	workload.step = [swap] {
		revise(swap->loaded, swap->revision);
		swap->applied = true;
	};
	reportMorph(workload, swap->loaded.window);
	return workload;
}

} // namespace

std::vector<Workload> morphWorkloads(Context& context) {
	std::vector<Workload> workloads;
	workloads.push_back(captureWorkload(context));
	for(Workload& workload : tickWorkloads(context)) workloads.push_back(std::move(workload));
	workloads.push_back(revisionWorkload(context, true));
	workloads.push_back(revisionWorkload(context, false));
	return workloads;
}

} // namespace affresco::bench
