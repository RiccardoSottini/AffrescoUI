#pragma once

/// @file
/// What the benchmark's files share: a workload, the groups that create them, and what the groups need.

#include <affresco/affresco.hpp>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::bench {

/// One thing to measure. Each run calls prepare() (not measured), then step() (measured).
struct Workload {
	std::string name{};              ///< E.g. "update/400"; the first part names the group.
	std::string unit = "us";         ///< What the value is in: "ns", "us" or "ms", per operation.
	int runs = 9;                    ///< Measured runs; the value is their median.
	int operations = 1;              ///< Operations one step does: the value, allocations and memory are per operation.
	bool cpuTime = false;            ///< Measure the main thread's CPU time instead of the wall clock.
	std::function<void()> prepare{}; ///< Gets a run ready, e.g. a fresh repository; may be empty.
	std::function<void()> step{};    ///< The measured work.
	std::function<void(json&)> report{}; ///< Adds fields to the result after the runs, e.g. a percentile or memory.
};

/// A screen loaded the way affrescoui_launcher loads one, and its window. Both live as long as the Context.
struct LoadedScreen {
	Screen& screen; ///< The screen.
	Window& window; ///< Its window.
};

/// What the groups share: where the files are, and the windowing system once a group needs it.
///
/// Screens are kept until the end, after the workloads that use them; the Application goes last, with its windows.
class Context {
public:
	/// Sets where the inputs are.
	/// @param examples The examples, with the templates' folders (examples/templates.json).
	/// @param edits The canonical agent edits (tests/perf/edits).
	Context(std::filesystem::path examples, std::filesystem::path edits);

	/// The examples' directory.
	[[nodiscard]] const std::filesystem::path& examples() const noexcept { return examples_; }
	/// A template's folder, where its screen is.
	/// @param name E.g. "kanban".
	/// @return E.g. examples/flow.
	[[nodiscard]] std::filesystem::path templateFolder(const std::string& name) const;
	/// The canonical edits' directory.
	[[nodiscard]] const std::filesystem::path& edits() const noexcept { return edits_; }

	/// The windowing system, started on first use.
	/// @return The application.
	Application& application();

	/// Loads a screen into a new hidden window, as affrescoui_launcher does, without a state file or a host.
	/// @param document The screen document.
	/// @param baseDirectory Where its relative paths (fonts) are resolved from.
	/// @return The screen, kept until the Context goes.
	/// @throws ScreenError If it can't be built.
	LoadedScreen load(const json& document, const std::filesystem::path& baseDirectory);

	/// Builds a screen into a window created beforehand, as the "load" workload measures it.
	/// @param text The screen document, as text.
	/// @param baseDirectory Where its relative paths are resolved from.
	/// @param window An empty window.
	/// @return The screen, kept until the Context goes.
	/// @throws ScreenError If it can't be built.
	Screen& build(const std::string& text, const std::filesystem::path& baseDirectory, Window& window);
	/// Loads a screen without building it, as the "build" workload prepares it.
	/// @param text The screen document, as text.
	/// @param baseDirectory Where its relative paths are resolved from.
	/// @return The screen, kept until the Context goes.
	/// @throws ScreenError If it can't be read.
	Screen& create(const std::string& text, const std::filesystem::path& baseDirectory);

	/// Opens a hidden window for a document, sized from its "window" section.
	/// @param document The screen document.
	/// @return The window.
	Window& openWindow(const json& document);

private:
	/// Sets a screen up as affrescoui_launcher does: placeholder types, no host to talk to.
	/// @param screen The screen, not yet built.
	static void configure(Screen& screen);

	/// See examples().
	std::filesystem::path examples_, edits_;      ///< See edits().
	std::optional<Application> application_;      ///< Started by application().
	std::vector<std::unique_ptr<Screen>> loaded_; ///< Built or loaded so far; they go before the Application.
};

/// How many times longer a time limit is in this run: 100 under valgrind (the callgrind job, tests/perf/ci.sh),
/// which runs the code about that much slower, else 1. The limits guard against a hang; they aren't what is measured.
/// @return The factor.
[[nodiscard]] int slowdown();

/// A group's only workload, moved into its list (a braced list would copy it).
/// @param workload The workload.
/// @return A list of one.
[[nodiscard]] inline std::vector<Workload> single(Workload workload) {
	std::vector<Workload> workloads;
	workloads.push_back(std::move(workload));
	return workloads;
}

/// An executor a workload pumps by hand, on the main thread: where a model's or a screen's services post their
/// results (watch.cpp, forge.cpp, budgets.cpp).
class PumpedExecutor final : public Executor {
public:
	/// Queues a task.
	/// @param task The task.
	void post(std::function<void()> task) override {
		const std::scoped_lock lock(mutex_);
		tasks_.push_back(std::move(task));
		posted_.notify_all();
	}
	/// Runs posted tasks until a condition holds.
	/// @param done The condition.
	/// @param what Who should answer, for the error: "watch: the model".
	/// @throws std::runtime_error If it doesn't hold within 60 seconds (times slowdown()).
	void pumpUntil(const std::function<bool()>& done, std::string_view what) {
		const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60) * slowdown();
		while(!done()) {
			std::vector<std::function<void()>> tasks;
			{
				std::unique_lock lock(mutex_);
				if(!posted_.wait_until(lock, end, [this] { return !tasks_.empty(); }))
					throw std::runtime_error(std::string(what) + " didn't answer in time");
				tasks.swap(tasks_);
			}
			for(const auto& task : tasks) task();
		}
	}

private:
	std::mutex mutex_;                         ///< Guards tasks_.
	std::condition_variable posted_;           ///< Signalled at each post.
	std::vector<std::function<void()>> tasks_; ///< Waiting to run.
};

/// Creates a group's workloads.
using GroupFactory = std::function<std::vector<Workload>(Context&)>;

/// A family of workloads that share their setup, e.g. every "update/..." one.
struct Group {
	std::string prefix;  ///< The first part of its workloads' names, e.g. "update".
	GroupFactory create; ///< Creates them (the setup, such as windows, happens here).
};

/// The groups that need a window: load, update, revision, layout and frame (screens.cpp), editor (editor.cpp),
/// forge (forge.cpp), morph (morph.cpp), shapes and lens (lenses.cpp), style (style.cpp).
/// @return The groups.
[[nodiscard]] std::vector<Group> screenGroups();

/// The groups that need no window: expressions, commits, text (engine.cpp), history (history.cpp),
/// views (views.cpp, headless windows) and search (search.cpp).
/// @return The groups.
[[nodiscard]] std::vector<Group> engineGroups();

/// The media groups, which need no window (media.cpp): scene3d (world matrices of large scenes) and audio
/// (voices mixed and a sound rendered on a pulled engine, when the audio module is built).
/// @return The groups.
[[nodiscard]] std::vector<Group> mediaGroups();

/// The "history" group's workloads (history.cpp): 10,000 small commits on the Kanban template.
/// @param context The context.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> historyWorkloads(const Context& context);

/// The "forge" group's workloads (forge.cpp): Forge, the demo IDE, opened, typed into, its tabs switched, a file
/// searched for and its command palette run.
/// @param context The context.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> forgeWorkloads(Context& context);
/// "command/<cards>": an agent's command run beside the same steps as an action, on boards of 100, 400 and
/// 1,600 cards, and "commands/list": an agent's getCommands on Forge (commands.cpp).
/// @param context The context.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> commandWorkloads(Context& context);
/// "lisp/...": a program's function in an event and in a binding, beside the same as steps and as an expression,
/// and a reload when a definition changes (lisp.cpp).
/// @param context The context.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> lispWorkloads(Context& context);

/// The "views" group's workloads (views.cpp): a tree's 100,000-item folder opened then closed (two operations),
/// and a 100,000-row list scrolled to a new place and drawn, on headless windows.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> viewWorkloads(Context&);

/// The "watch" group's workloads (watch.cpp): a folder of 100,000 files listed and watched as a DirectoryModel,
/// and one file's change seen by it.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> watchWorkloads(Context&);

/// The "search" group's workloads (search.cpp): the services' search engine over 2,000 generated files, a word
/// with one thread and with eight, an expression, and a capped search.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> searchWorkloads(Context&);

/// The "data" group's workloads (data.cpp): the data store alone, one record written and its queries brought up
/// to date over 400 and 10,000 records (with and without a unique field), and one write with a full journal.
/// @param context Unused: the store needs no windows.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> dataWorkloads(Context& context);

/// The "syntax" group's workloads (syntax.cpp): a 100,000-line C++ file parsed and highlighted, and one
/// keystroke in it parsed again and its screen highlighted, with a budget checked when AFFRESCOUI_PERF_BUDGETS is set.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> syntaxWorkloads(Context&);

/// The "net" group's workloads (net.cpp): bursts of 10,000 and 400,000 small masked WebSocket frames read by
/// the server's frame reader, with no socket.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> netWorkloads(Context& /*context*/);

/// The "editor" group's workloads (editor.cpp): typing in 1,000 and 100,000 lines and scrolling 10,000 and
/// 1,000,000 on hidden windows, each operation drawn, with 99th-percentile budgets checked when AFFRESCOUI_PERF_BUDGETS is set.
/// @param context Where the fonts are, and the windowing system.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> editorWorkloads(Context& context);
/// The "canvas" group's workloads (canvas.cpp): a canvas of 100,000 items panned to a new place and drawn, and
/// the same with 1,000 items, on headless windows.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> canvasWorkloads(Context&);

/// The "tempera" group's workloads (tempera.cpp): a 20,000 by 20,000 image opened, panned and painted, with
/// budgets when AFFRESCOUI_PERF_BUDGETS is set.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> temperaWorkloads(Context&);
/// The "graph" group's workloads (graph.cpp): a 1,000-node graph set and drawn, and one of its nodes dragged
/// (a frame per pointer move), on a headless window.
/// @param context Where the fonts are.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> graphWorkloads(const Context&);

/// The "budgets" group's workloads (budgets.cpp): the budgets no other workload measures, an idle second, a
/// 50 MB file opened, Forge started cold and Forge with 10 tabs and a terminal (BENCHMARKS.md).
/// @param context The context.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> budgetWorkloads(Context& context);

/* Scaling (scaling_screens.cpp, scaling_engine.cpp): "scaling/<area>/<n>", the same work at sizes that double */

/// The sizes an area is measured at: 5 that double from the smallest, 7 at night.
/// @param smallest The first size.
/// @param large The long checks' sizes.
/// @return The sizes, smallest first.
[[nodiscard]] inline std::vector<int> scalingSizes(int smallest, bool large) {
	std::vector<int> sizes;
	for(int i = 0, size = smallest; i < (large ? 7 : 5); ++i, size *= 2) sizes.push_back(size);
	return sizes;
}

/// A scaling workload's name.
/// @param area The area, e.g. "update" or "text/shape".
/// @param size n.
/// @return "scaling/<area>/<n>".
[[nodiscard]] inline std::string scalingName(std::string_view area, int size) {
	return "scaling/" + std::string(area) + "/" + std::to_string(size);
}

/// One workload per size.
/// @param sizes The sizes.
/// @param create Makes the workload of one size.
/// @return The workloads, in the order of the sizes.
template <class Create> [[nodiscard]] std::vector<Workload> perSize(const std::vector<int>& sizes, Create create) {
	std::vector<Workload> workloads;
	workloads.reserve(sizes.size());
	for(const int size : sizes) workloads.push_back(create(size));
	return workloads;
}

/// The scaling groups that need a window: the Kanban template by its cards, and adversarial screens.
/// @param large The long checks' sizes.
/// @return The groups.
[[nodiscard]] std::vector<Group> scalingScreenGroups(bool large);

/// The scaling groups that need no window: the checker, history, expressions, text, the editor and peers.
/// @param large The long checks' sizes.
/// @return The groups.
[[nodiscard]] std::vector<Group> scalingEngineGroups(bool large);

/// Reads a whole file.
/// @param path The file.
/// @return Its contents.
/// @throws std::runtime_error If it can't be read.
[[nodiscard]] std::string readFile(const std::filesystem::path& path);

/// A screen file as a history holds it: its "include" files merged in (an app's entry screen also its models
/// and their seed records), and its state.
/// @param file The screen file.
/// @return The document.
/// @throws std::exception If it can't be read or isn't a valid screen.
[[nodiscard]] json screenDocument(const std::filesystem::path& file);

/// A screen document as a history holds it: its "include" files merged in, and its state.
/// @param document The document, as read from its file.
/// @param directory The folder its includes are relative to.
/// @return The document.
/// @throws std::exception If it isn't a valid screen or an include can't be read.
[[nodiscard]] json screenDocument(const json& document, const std::filesystem::path& directory);

/// A template's document as the host reads it: an app's entry screen with its includes, its models and their
/// seed records (app.json's "data") merged in; without an app.json, its index.screen.json (or the screen named after
/// the folder) as written.
/// @param folder The template's folder.
/// @return The document.
/// @throws std::exception If the app or the screen can't be read.
[[nodiscard]] json appDocument(const std::filesystem::path& folder);

/// A template's folder in JSON: its json/ beside its lisp/, or the folder itself. The canonical edits
/// (tests/perf/edits) are JSON edits of a JSON document: in a program, the same nodes are its definitions' to change.
/// @param folder The template's folder.
/// @return The folder of its JSON notation.
[[nodiscard]] std::filesystem::path jsonNotation(const std::filesystem::path& folder);

/// The Kanban template with its four columns filled to a number of cards, by copying its own cards in turn.
/// @param directory The Kanban template's folder.
/// @param cards The cards in total; the template's own count, 12, leaves it as it is.
/// @return The document, its includes and seed records merged in.
/// @throws std::exception If the app can't be read, or its issues have no seed records.
[[nodiscard]] json kanbanWithCards(const std::filesystem::path& directory, int cards);

/// Runs the updates that state changes have queued, as the end of a routed event does, without drawing: a key
/// release that no panel has the focus for and no shortcut uses.
/// @param window The window.
inline void runQueuedUpdates(Window& window) { window.routeKey({Key::Unknown, 0, Action::Release, {}}); }

/// Lays the window out, without drawing.
/// @param window The window.
inline void layOut(Window& window) { static_cast<void>(window.panelAt({})); }

/// A screen of 50,000 panels: a keyed list of 25,000 rows, each a row and a label showing its item's value,
/// with a "touch" action that changes one item's value (screens.cpp).
/// @return The document.
[[nodiscard]] json fiftyThousandPanels();

/// How many panels a tree has (screens.cpp).
/// @param panel The tree's root.
/// @return The panels, the root included.
[[nodiscard]] std::size_t panelCount(const Panel& panel);

/// The "update" workloads that dependency tracking is judged on (tracking.cpp, tests/perf/PROFILE.md): a state
/// change one label reads, a record written, an app-shaped screen of 50,000 panels, list edits, a computed value and
/// parameters, a program's rows and an animation's frame. Registered in screenGroups() as a second "update" group;
/// each sets its screen up on its first run.
/// @param context The context.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> trackingUpdateWorkloads(Context& context);
/// The "revision" workloads that dependency tracking is judged on (tracking.cpp): a revision that sets one
/// state key, and one that changes one label, on the Kanban template filled to 14, 100 and 400 cards.
/// @param context The context.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> trackingRevisionWorkloads(Context& context);

/// The "morph" workloads (morph.cpp), on the Kanban template filled to 400 cards: a capture, a frame of every card
/// moving computed and drawn, and a revision with Morph on and off. Registered in screenGroups().
/// @param context The context.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> morphWorkloads(Context& context);

/// The "shapes" workload (lenses.cpp), on the Kanban template filled to 400 cards: every collection's shape inferred.
/// Registered in screenGroups().
/// @param context The context.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> shapesWorkloads(Context& context);

/// The "lens" workloads (lenses.cpp), on the Kanban template filled to 400 cards: the board switched to the calendar
/// lens, and one card's title changed with and without it. Registered in screenGroups().
/// @param context The context.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> lensWorkloads(Context& context);

/// The "filter" workloads (filter.cpp), on the Kanban template filled to 400 cards: one card's title changed with
/// the card lists filtered by a text every card holds, and with none. Registered in screenGroups().
/// @param context The context.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> filterWorkloads(Context& context);

/// The "forms" workloads (forms.cpp), on the music player template: the form chosen again after a resize, the switch
/// to the mini form before Morph, and an update with forms and with none. Registered in screenGroups().
/// @param context The context.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> formWorkloads(Context& context);

/// The "portals" workloads (portals.cpp), on the music player's transport and a Kanban card: a portal opened, an
/// update its part reads with the part cut out, with none and with the part copied in the app's own tree, and eight
/// cards' portals finding their cards again after a sort, with none. Registered in screenGroups().
/// @param context The context.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> portalWorkloads(Context& context);

/// The "style" workloads (style.cpp), on the Kanban template filled to 400 cards: a frame with no style, with raised
/// cards and under a translucent menu that blurs what is behind it, a scroll under that menu, a spring's tick and a
/// pointer move while a card is carried, each with its draw calls and backdrop counters. Registered in
/// screenGroups().
/// @param context The context.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> styleWorkloads(Context& context);

/// The "draw" workloads of the recogniser (sketch.cpp): 32 strokes of 256 points recognised as marks, as a drawing
/// ends. Registered in engineGroups().
/// @param context The context (unused: the drawing is generated).
/// @return The workloads.
[[nodiscard]] std::vector<Workload> sketchWorkloads(Context& context);

/// The "layers" workloads (layers.cpp), on the Kanban template: a 10,000-commit history's layers listed, an agent's
/// layer of three runs hidden 1,000 commits deep, a drag frame of its fade beside Morph's own, and an update with the
/// empty view beside a twin never viewed. Registered in screenGroups().
/// @param context The context.
/// @return The workloads.
[[nodiscard]] std::vector<Workload> layerWorkloads(Context& context);

/* Allocation counting (allocations.cpp): every operator new in the process is counted */

/// How many times operator new has been called since the program started.
[[nodiscard]] std::uint64_t allocationCount() noexcept;
/// The bytes allocated with operator new and not yet deleted.
[[nodiscard]] std::int64_t liveBytes() noexcept;

} // namespace affresco::bench
