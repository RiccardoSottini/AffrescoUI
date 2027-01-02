/// @file
/// automation::run: loads each scenario's screen fresh, picks a headless or a hidden OpenGL window, plays the
/// steps, and reports.

#include "affresco/automation/Scenarios.hpp"

#include "Headless.hpp" // the render module's headless window and manual clock
#include "Internal.hpp"
#include "Player.hpp"
#include "ScratchFolder.hpp" // the screen module's

#include <affresco/Screen.hpp>
#include <affresco/core/Executor.hpp>
#include <affresco/lisp/Document.hpp>
#include <affresco/notation/Notation.hpp>
#include <affresco/render/Application.hpp>

#include <algorithm>
#include <fstream>
#include <memory>
#include <optional>

namespace affresco::automation {

namespace {

/// Reads a whole file.
/// @param path The file.
/// @return Its text.
/// @throws std::runtime_error If it can't be read.
std::string readText(const std::filesystem::path& path) {
	std::ifstream file(path, std::ios::binary);
	if(!file) throw std::runtime_error("could not read " + path.string());
	return detail::readRest(file, path);
}

/// A whole number of a screen's "window" section, or its default (Screen::createWindow's defaults: 800 x 600,
/// no minimum). `affrescoui check` reports a malformed section; a scenario only needs the numbers.
/// @param window The section.
/// @param key "width", "height", "minWidth" or "minHeight".
/// @param fallback Its default.
/// @return The number.
int sizeIn(const json& window, const char* key, int fallback) {
	return window.is_object() && window.contains(key) && window[key].is_number_integer() ? window[key].get<int>()
	                                                                                     : fallback;
}

/// Where what a screen's channels post goes while a scenario plays: nowhere. Their sockets are looked for in a
/// folder with no host, so nothing connects, and an Application's posted tasks only run inside Application::run,
/// which a scenario never calls. Safe from any thread.
class NoPeers final : public Executor {
public:
	/// Drops the task.
	void post(std::function<void()> /*task*/) override {}
};

/// Plays one scenario on a screen loaded from the text of its document.
///
/// The screen plays alone: its channels look for their hosts in a folder where there are none (unconnectedScreen()),
/// so they show their "disconnected" state every time; a step sends what a channel would with an action named
/// `<channel>:<type>`.
/// @param scenario The scenario.
/// @param document The screen's document, as JSON text: a program's as its source, from its file (screenDocument()) or
/// passed in (Options::document) alike, so that its steps can change its definitions.
/// @param options How to play it.
/// @param scratch A folder of the run's own.
/// @param result Receives its failures and pictures.
void play(const Scenario& scenario, const std::string& document, const Options& options,
          const std::filesystem::path& scratch, ScenarioResult& result) {
	json read = parseUntrusted(document);
	if(lisp::hasProgram(read)) read = lisp::buildDocument(read); // its window is among what it builds
	const json settings = read.value("window", json::object());
	const int width = sizeIn(settings, "width", 800), height = sizeIn(settings, "height", 600);
	const std::string title = settings.is_object() && settings.contains("title") && settings["title"].is_string()
	                              ? settings["title"].get<std::string>()
	                              : "AffrescoUI";

	// Declared before the screen, so they outlive it: a screen disconnects from its window when it goes
	affresco::detail::ManualClock clock;
	NoPeers noPeers;
	detail::Peers peers; // the channels `command` steps speak on: the screen keeps references to them
	std::optional<Application> application;
	std::unique_ptr<Window> headless;
	Window* window = nullptr;
	if(scenario.needsPictures) {
		if(!options.pictures) throw std::runtime_error("it draws pictures, and this run has no OpenGL");
		window = &application.emplace(ApplicationOptions{&clock, true}).createWindow(title, width, height);
	} else {
		headless = affresco::detail::createHeadlessWindow(width, height, clock, title);
		window = headless.get();
	}
	window->setMinSize(sizeIn(settings, "minWidth", 0), sizeIn(settings, "minHeight", 0));
	window->morph().setEnabled(scenario.morph); // whatever the environment says: every run draws the same

	Screen screen = unconnectedScreen(document, scenario.screen.parent_path(), scratch / "no-host");
	screen.setPlaceholderTypes(true);  // as affrescoui_launcher does
	screen.services().setInline(true); // a service's results arrive before its call returns: the same every run
	if(options.prepare) options.prepare(screen);
	screen.build(*window);
	const std::shared_ptr<void> attached = options.attach ? options.attach(screen, *window) : nullptr;
	screen.startChannels(noPeers);
	detail::Player({screen, *window, clock, scenario, options, scratch, peers}, result).play();
}

/// Plays one scenario, catching what keeps it from starting.
/// @param scenario The scenario.
/// @param options How to play it.
/// @param scratch A folder of the run's own.
/// @return How it went.
ScenarioResult runScenario(const Scenario& scenario, const Options& options, const std::filesystem::path& scratch) {
	ScenarioResult result{scenario.name, {}, {}, 0};
	try {
		play(scenario, options.document ? *options.document : screenDocument(scenario.screen), options, scratch,
		     result);
	} catch(const std::exception& error) { // the screen didn't load or build: step 0
		result.failures.push_back({0, std::string("could not start: ") + error.what()});
	}
	return result;
}

} // namespace

Report run(const ScenarioFile& file, const Options& options) {
	Report report{file.path, {}};
	const affresco::detail::ScratchFolder scratch;
	for(const Scenario& scenario : file.scenarios) {
		if(!options.only.empty() && std::ranges::find(options.only, scenario.name) == options.only.end()) continue;
		if(scratch.path().empty()) {
			report.scenarios.push_back({scenario.name, {{0, "could not create a temporary folder"}}, {}, 0});
			continue;
		}
		report.scenarios.push_back(runScenario(scenario, options, scratch.path()));
	}
	return report;
}

std::size_t Report::passed() const noexcept {
	return static_cast<std::size_t>(std::ranges::count_if(scenarios, &ScenarioResult::passed));
}

std::size_t Report::failed() const noexcept { return scenarios.size() - passed(); }

std::string Report::text() const {
	std::string out = file.filename().string() + ": " + std::to_string(passed()) + " passed, " +
	                  std::to_string(failed()) + " failed\n";
	for(const ScenarioResult& scenario : scenarios)
		for(const Failure& failure : scenario.failures)
			out += "FAILED " + scenario.name + (failure.step ? ", step " + std::to_string(failure.step) : "") + ": " +
			       failure.problem + "\n";
	return out;
}

json Report::toJson() const {
	json failures = json::array();
	for(const ScenarioResult& scenario : scenarios)
		for(const Failure& failure : scenario.failures)
			failures.push_back({{"scenario", scenario.name}, {"step", failure.step}, {"problem", failure.problem}});
	json played = json::array();
	for(const ScenarioResult& scenario : scenarios)
		played.push_back(
		    {{"name", scenario.name}, {"passed", scenario.passed()}, {"stepMilliseconds", scenario.stepMilliseconds}});
	return {{"file", file.filename().string()},
	        {"passed", passed()},
	        {"failed", failed()},
	        {"failures", failures},
	        {"scenarios", played}};
}

namespace {

/// A loaded screen's document, as a scenario plays it: a program as its source, since what it builds isn't its
/// own to edit.
/// @param screen The screen.
/// @return The JSON text.
std::string sourceJson(Screen& screen) {
	const json& source = screen.versions().sourceDocument();
	return lisp::hasProgram(source) ? source.dump() : screen.documentJson();
}

} // namespace

std::string screenDocument(const std::filesystem::path& screen) {
	std::error_code error;
	const bool wholeApp = std::filesystem::is_directory(screen, error) || notation::isNamedDocument(screen, "app");
	const std::filesystem::path manifest = wholeApp ? screen : Screen::appOf(screen); // fromApp() takes a folder
	if(manifest.empty()) return lisp::jsonText(readText(screen), screen);             // JSON, Lisp or a program
	Screen app = Screen::fromApp(manifest, {}, Screen::History::InMemory);
	return sourceJson(app);
}

// A scenario can play on an agent's proposal (`run_scenarios`), which must not reach a reviewer's socket through a
// channel's absolute path.
Screen unconnectedScreen(const std::string& document, const std::filesystem::path& directory,
                         const std::filesystem::path& nowhere) {
	Screen screen = Screen::fromString(document, directory);
	json loaded = parseUntrusted(sourceJson(screen)); // the includes in place
	if(lisp::hasProgram(loaded)) {
		screen.allowChannels(false); // what a program builds can't be pointed elsewhere: nothing it declares connects
	} else if(loaded.contains("channels") && loaded["channels"].is_object()) {
		for(auto& [name, channel] : loaded["channels"].items())
			if(channel.is_object()) channel["socket"] = "none.sock";
		screen = Screen::fromString(loaded.dump(), directory);
	}
	screen.setSocketDirectory(nowhere);
	return screen;
}

void buildHeadless(Screen screen) {
	const json settings = parseUntrusted(screen.documentJson()).value("window", json::object());
	// Declared before the screen, so they outlive it: a screen disconnects from its window when it goes
	const affresco::detail::ManualClock clock;
	const std::unique_ptr<Window> window =
	    affresco::detail::createHeadlessWindow(sizeIn(settings, "width", 800), sizeIn(settings, "height", 600), clock);
	Screen built = std::move(screen);
	built.setPlaceholderTypes(true); // as affrescoui_launcher does
	built.setPlaceholderCalls(true); // the natives are its host's, and no host is here (a host's own window)
	built.build(*window);
	window->render();
}

} // namespace affresco::automation
