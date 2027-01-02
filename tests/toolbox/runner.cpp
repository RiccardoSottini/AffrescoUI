/// @file
/// The Toolbox sweep's runner: plays scenario files with the automation module (affresco::automation) on windows that
/// carry the host's Toolbox, as an app's window in the host does, and writes what each scenario did to the Toolbox
/// and the app as one JSON line, for tests/toolbox/sweep.py to judge.
///
/// Usage: affrescoui_toolbox_runner --out FILE.jsonl [--pictures DIR] SCENARIOS.json...
///
/// With --pictures, scenarios play in a hidden OpenGL window and their "capture" steps are saved in DIR (a picture of
/// a failure, for a person to look at); without, they play headless and draw nothing.
///
/// Each window gets the host's lens chooser, Sculpt, Draw, form chooser, Style and the Toolbox that offers them
/// (apps/ui/launcher/Session.cpp, Session::openTools()), with no data folder, so nothing is kept between scenarios.
/// Sculpt has no portals to cut out into: the automation module gives the window, not the application that would open a
/// portal's window.
///
/// A line is `{"file", "scenario", "failures": [{"step", "problem"}], "steps", "timeline": [...], "commits": [...],
/// "proposals": [...], "log": [...], "undo": {...}}`. The timeline is what the window showed, each time it changed:
/// the tool on, the strip and the tools it offers, a pick, a choice and its options, a drawing, the sculpting note,
/// a question, the revision and the proposals waiting; it is read every 8 ms of the scenario's clock and at each key
/// and button the app hears. The commits are those that landed during the scenario, with their author and message;
/// "undo" says whether reverting them, newest first, brings the document back exactly as it was loaded. The log holds
/// the warnings and errors the library logged meanwhile. Lines are written as each scenario ends, so a scenario that
/// hangs or crashes the runner is the one after the last line.

#include "Draw.hpp"
#include "Forms.hpp"
#include "Lenses.hpp"
#include "Sculpt.hpp"
#include "Style.hpp"
#include "Toolbox.hpp"
#include "surfaces/Surfaces.hpp"

#include <affresco/Screen.hpp>
#include <affresco/automation/Scenarios.hpp>
#include <affresco/core/Log.hpp>
#include <affresco/render/Accessibility.hpp>
#include <affresco/render/Window.hpp>
#include <affresco/services/Grants.hpp>

#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace automation = affresco::automation;
using affresco::json;

/// How often the window is read, in milliseconds of the scenario's clock.
constexpr double readEveryMs = 8.0;
/// The most timeline entries and log lines a scenario keeps: past them, the rest are counted, not kept.
constexpr std::size_t keptEntries = 400;

/// What one scenario did, filled while it plays. Main thread only.
struct Record {
	json timeline = json::array();  ///< What the window showed, each time it changed.
	json log = json::array();       ///< Warnings and errors logged.
	json last;                      ///< The latest timeline entry, without its time.
	std::size_t dropped = 0;        ///< Entries and lines past keptEntries.
	double elapsedMs = 0.0;         ///< The scenario's clock, as the reading timer counts it.
	json commits = json::array();   ///< The commits that landed.
	json proposals = json::array(); ///< The proposals waiting at the end.
	json undo;                      ///< What reverting the commits did; null when none landed.
	json lastState;                 ///< The screen's state at the reading before, to say which of its keys changed.
};

/// The record of the scenario playing, or nullptr between scenarios: the log sink writes into it.
Record* playing = nullptr; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): the sink is a plain function

/// Appends to a capped list.
/// @param list The list.
/// @param entry The entry.
/// @param record Counts it when the list is full.
void append(json& list, json entry, Record& record) {
	if(list.size() < keptEntries) list.push_back(std::move(entry));
	else ++record.dropped;
}

/// The tool on, by its name: the corner mark names it ("Sculpt is on. ..."), and Use has none.
/// @param window The window.
/// @return The name, "Use" when the window has none on.
std::string toolName(const affresco::Window& window) {
	if(window.tool() == affresco::Tool::Use) return "Use";
	const affresco::Panel* const mark = window.toolMark();
	if(!mark) return "?";
	const std::string label = mark->accessibleLabel();
	const std::size_t end = label.find(" is on");
	return end == std::string::npos ? label : label.substr(0, end);
}

/// The elements of an accessibility tree, flattened: each with a role or a name, as `{"role", "name", "selected"}`.
/// @param node The tree.
/// @param into Receives them.
void flatten(const affresco::AccessibleNode& node, json& into) {
	if(!node.role.empty() || !node.name.empty()) {
		json entry{{"role", node.role}, {"name", node.name}};
		if(node.state.selected) entry["selected"] = *node.state.selected;
		into.push_back(std::move(entry));
	}
	for(const affresco::AccessibleNode& child : node.children) flatten(child, into);
}

/// The names a panel and the panels in it give (accessibleName()), each once, joined with spaces.
/// @param panel The panel.
/// @param into Receives them.
void namesIn(const affresco::Panel& panel, std::string& into) {
	if(const std::string name = affresco::accessibleName(panel); !name.empty() && !into.contains(name))
		into += (into.empty() ? "" : " ") + name;
	for(const std::unique_ptr<affresco::Panel>& child : panel.children()) namesIn(*child, into);
}

/// The tools the strip offers, by name, the one on first marked: read from its radio buttons.
/// @param window The window, its strip open.
/// @return The names.
json offeredTools(const affresco::Window& window) {
	json elements = json::array();
	flatten(affresco::accessibilityTree(*window.toolbox()), elements);
	json names = json::array();
	for(const json& element : elements)
		if(element.value("role", "") == "radio") names.push_back(element.value("name", ""));
	return names;
}

/// What the window shows of the Toolbox and the app now, and whether the pointer is on the strip.
/// @param screen The app's screen.
/// @param window Its window.
/// @return The entry, without its time.
json readWindow(const affresco::Screen& screen, const affresco::Window& window) {
	json entry{{"tool", toolName(window)},        {"strip", window.toolboxOpen()},
	           {"picking", window.picking()},     {"choosing", window.choosing()},
	           {"sketching", window.sketching()}, {"sculpting", window.sculpting()},
	           {"revision", screen.revision()},   {"proposals", screen.proposals().size()}};
	if(window.toolboxOpen() && window.toolbox()) {
		entry["offered"] = offeredTools(window);
		entry["overStrip"] = window.toolbox()->screenBounds().contains(window.pointer()); // a click there is the strip's
	}
	if(affresco::Panel* const chooser = window.chooser()) {
		json elements = json::array();
		flatten(affresco::accessibilityTree(*chooser), elements);
		entry["chooser"] = std::move(elements);
	}
	if(const affresco::Panel* const layer = window.sculptLayer()) {
		std::string shown; // the note, a live region in the layer, and any caption the halo has
		namesIn(*layer, shown);
		if(!shown.empty()) entry["sculptNote"] = shown;
	}
	if(const affresco::Panel* const layer = window.sketchLayer()) {
		std::string shown; // the hint, and the caption of the place the mark under way resolved to
		namesIn(*layer, shown);
		if(!shown.empty()) entry["sketchShown"] = shown;
	}
	if(const affresco::Panel* const question = window.confirmation())
		entry["question"] = affresco::accessibleName(*question);
	return entry;
}

/// Adds what the window shows, and which keys of the screen's state changed since the reading before, to the
/// timeline, when it differs from the entry before.
/// @param record The scenario's record.
/// @param screen The app's screen.
/// @param window Its window.
void note(Record& record, const affresco::Screen& screen, const affresco::Window& window) {
	json entry = readWindow(screen, window);
	json state = json::parse(screen.stateJson());
	if(record.lastState.is_object()) {
		json changed = json::array();
		for(const auto& [key, value] : state.items())
			if(!record.lastState.contains(key) || record.lastState[key] != value) changed.push_back(key);
		if(!changed.empty()) entry["stateChanged"] = std::move(changed);
	}
	record.lastState = std::move(state);
	if(entry == record.last) return;
	record.last = entry;
	entry["ms"] = record.elapsedMs;
	append(record.timeline, std::move(entry), record);
}

/// The host's tools on one app's window, and the record of what the scenario does with them. Made by the attach
/// hook once the screen is built; let go before the screen and the window, which it refers to.
class Attached {
public:
	/// Attaches the tools as Session::openTools() does (without Wire, Layers and portals), and starts reading.
	/// @param screen The app's screen; outlives this.
	/// @param window Its window; outlives this.
	/// @param record The scenario's record; outlives this.
	Attached(affresco::Screen& screen, affresco::Window& window, Record& record)
	    : screen_(screen), window_(window), record_(record), loaded_(json::parse(screen.documentJson())),
	      loadedRevision_(screen.revision()),
	      lenses_(
	          screen, window, [&screen](const affresco::Panel& panel) { return screen.collectionAt(panel); },
	          std::filesystem::path{}, false),
	      sculpt_(screen, window), draw_(screen, window),
	      forms_(window,
		         host::Forms::Link{
	                 [&screen] { return host::formsOf(screen.forms()); }, [&screen] { return screen.form(); },
	                 [&screen](const std::string& name) { return screen.setForm(name); },
	                 [&screen] { return screen.pinnedForm(); },
	                 [&screen](std::function<void()> changed) { screen.onFormChanged(std::move(changed)); }},
		         std::filesystem::path{}),
	      style_(screen, window), toolbox_(screen, window, &lenses_, &forms_, &style_) {
		keys_ = window.onKey.connect([this](const affresco::KeyEvent&) { note(record_, screen_, window_); });
		buttons_ = window.onMouseButton.connect(
		    [this](const affresco::MouseButtonEvent&) { note(record_, screen_, window_); });
		note(record_, screen_, window_);
		schedule();
	}

	/// Stops reading, then records the commits that landed and whether reverting them restores the document.
	// NOLINTNEXTLINE(bugprone-exception-escape): only running out of memory escapes, which ends the program anyway
	~Attached() {
		try {
			window_.cancelTimer(timer_);
			window_.onKey.disconnect(keys_);
			window_.onMouseButton.disconnect(buttons_);
			note(record_, screen_, window_);
			finish();
		} catch(const std::exception& error) { // a destructor throws nothing; the failure is the record's
			record_.undo = {{"error", error.what()}};
		} catch(...) { // nothing else is thrown, but nothing may leave a destructor
			record_.undo = nullptr;
		}
	}
	Attached(const Attached&) = delete;            ///< It holds connections to the window.
	Attached& operator=(const Attached&) = delete; ///< It holds connections to the window.

private:
	/// Reads the window again in readEveryMs.
	void schedule() {
		timer_ = window_.setTimer(readEveryMs, [this] {
			record_.elapsedMs += readEveryMs;
			note(record_, screen_, window_);
			schedule();
		});
	}

	/// Records the commits that landed and the proposals waiting, and reverts the commits newest first, comparing the
	/// document with the one loaded.
	void finish() {
		for(const affresco::CommitInfo& commit : screen_.log())
			if(commit.number > loadedRevision_)
				record_.commits.push_back({{"number", commit.number},
				                           {"author", commit.author},
				                           {"committer", commit.committer},
				                           {"message", commit.message},
				                           {"proposal", commit.proposal}});
		for(const affresco::ProposalInfo& proposal : screen_.proposals())
			record_.proposals.push_back(
			    {{"author", proposal.author}, {"message", proposal.message}, {"touches", proposal.touches}});
		if(record_.commits.empty()) return;
		json reverted = json::array();
		for(auto commit = record_.commits.rbegin(); commit != record_.commits.rend(); ++commit) {
			std::string error;
			const bool done = screen_.revert((*commit)["number"].get<int>(), &error);
			reverted.push_back({{"number", (*commit)["number"]}, {"reverted", done}, {"error", error}});
		}
		const json now = json::parse(screen_.documentJson());
		const json difference = json::diff(loaded_, now);
		record_.undo = {{"reverted", std::move(reverted)}, {"restores", difference.empty()}};
		if(!difference.empty())
			record_.undo["difference"] = difference.size() > 8 ? json(difference.dump().substr(0, 600)) : difference;
	}

	affresco::Screen& screen_;         ///< The app's screen.
	affresco::Window& window_;         ///< Its window.
	Record& record_;                   ///< The scenario's record.
	const json loaded_;                ///< The document as loaded.
	const int loadedRevision_;         ///< The revision as loaded.
	std::uint64_t timer_ = 0;          ///< The reading timer.
	affresco::Connection keys_ = 0;    ///< Reading at each key.
	affresco::Connection buttons_ = 0; ///< Reading at each button.
	host::Lenses lenses_;              ///< The lens chooser.
	host::Sculpt sculpt_;              ///< Sculpt.
	host::Draw draw_;                  ///< Draw.
	host::Forms forms_;                ///< The form chooser.
	host::Style style_;                ///< Style.
	host::Toolbox toolbox_;            ///< The Toolbox, offering the tools above; let go first.
};

/// One scenario's line.
/// @param file The scenarios file.
/// @param result How it went.
/// @param record What it did.
/// @return The line's object.
json lineOf(const std::filesystem::path& file, const automation::ScenarioResult& result, const Record& record) {
	json failures = json::array();
	for(const automation::Failure& failure : result.failures)
		failures.push_back({{"step", failure.step}, {"problem", failure.problem}});
	return {{"file", file.filename().string()}, {"scenario", result.name},     {"failures", std::move(failures)},
	        {"steps", result.stepsPlayed},      {"timeline", record.timeline}, {"commits", record.commits},
	        {"proposals", record.proposals},    {"log", record.log},           {"undo", record.undo},
	        {"dropped", record.dropped}};
}

/// Prepares each screen as the rendering check's runner does (tests/render/runner.cpp): the example surfaces at a
/// fixed time, and a shell and git for the apps that ask for them. No workspace folder is opened.
/// @param screen The screen, not built yet.
void prepare(affresco::Screen& screen) {
	for(const char* program : {"shell", "sh", "git"}) // a machine without one plays without it
		static_cast<void>(affresco::services::grantProgram(screen.services(), program));
	examples::registerSurfaces(screen, 1.25);
}

/// Plays every scenario of the files, one at a time, writing a line for each as it ends.
/// @param files The scenario files.
/// @param out The lines' file.
/// @param pictures Where captures go; empty to play headless.
/// @return How many scenarios had a failure.
/// @throws affresco::DocumentError If a file is malformed.
std::size_t playAll(const std::vector<std::filesystem::path>& files, std::ofstream& out,
                    const std::filesystem::path& pictures) {
	std::size_t failed = 0;
	for(const std::filesystem::path& file : files) {
		const automation::ScenarioFile scenarios = automation::ScenarioFile::load(file);
		for(const automation::Scenario& scenario : scenarios.scenarios) {
			Record record;
			automation::Options options;
			options.pictures = !pictures.empty(); // headless unless asked: the sweep checks behaviour, never pixels
			options.output = pictures;
			options.only = {scenario.name};
			options.prepare = prepare;
			options.attach = [&record](affresco::Screen& screen, affresco::Window& window) -> std::shared_ptr<void> {
				return std::make_shared<Attached>(screen, window, record);
			};
			playing = &record;
			const automation::Report report = automation::run(scenarios, options);
			playing = nullptr;
			for(const automation::ScenarioResult& result : report.scenarios) {
				failed += result.passed() ? 0U : 1U;
				out << lineOf(file, result, record).dump() << '\n' << std::flush;
			}
		}
	}
	return failed;
}

/// Adds the scenario files an argument names.
/// @param given A scenarios file, or a folder of them.
/// @param files The files to play, in order.
void addScenarios(const std::filesystem::path& given, std::vector<std::filesystem::path>& files) {
	if(!std::filesystem::is_directory(given)) return files.push_back(given);
	const std::vector<std::filesystem::path> found = automation::scenariosIn(given);
	files.insert(files.end(), found.begin(), found.end());
}

} // namespace

/// Plays the scenario files named by the arguments.
/// @param argc The argument count. @param argv The arguments (see the usage line at the top).
/// @return 0 when every scenario played (failures are in the lines), 2 on bad arguments, 1 if a file couldn't be read.
// NOLINTNEXTLINE(bugprone-exception-escape): only running out of memory escapes, which ends the program anyway
int main(int argc, char** argv) {
	const std::vector<std::string_view> args(argv + 1, argv + argc);
	std::filesystem::path outPath, pictures;
	std::vector<std::filesystem::path> files;
	for(std::size_t i = 0; i < args.size(); ++i) {
		if(args[i] == "--out" && i + 1 < args.size()) outPath = args[++i];
		else if(args[i] == "--pictures" && i + 1 < args.size()) pictures = args[++i];
		else addScenarios(args[i], files);
	}
	if(outPath.empty() || files.empty()) {
		std::cerr << "usage: affrescoui_toolbox_runner --out FILE.jsonl [--pictures DIR] SCENARIOS|FOLDER...\n";
		return 2;
	}
	// The library's warnings and errors go to the scenario playing; nothing else is printed
	affresco::setLogSink([](affresco::LogLevel level, std::string_view message) {
		if(level != affresco::LogLevel::Warning && level != affresco::LogLevel::Error) return;
		if(playing)
			append(playing->log,
			       std::string(level == affresco::LogLevel::Error ? "error: " : "warning: ") + std::string(message),
			       *playing);
	});
	try {
		std::ofstream out(outPath, std::ios::app);
		if(!out) {
			std::cerr << "affrescoui_toolbox_runner: can't write " << outPath.string() << '\n';
			return 1;
		}
		const std::size_t failed = playAll(files, out, pictures);
		std::cout << failed << " scenarios with failures\n";
		return EXIT_SUCCESS;
	} catch(const std::exception& error) {
		std::cerr << "affrescoui_toolbox_runner: " << error.what() << '\n';
	} catch(...) { // nothing else is thrown, but nothing may leave main
		std::cerr << "affrescoui_toolbox_runner: failed\n";
	}
	return EXIT_FAILURE;
}
