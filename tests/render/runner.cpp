/// @file
/// The rendering check's runner: plays scenario files with the automation module (affresco::automation) and
/// prints one line per picture, then the totals, as check.py has always printed them.
///
/// Usage: affrescoui_render_runner [--goldens DIR] [--out DIR] [--update] [--only NAME] FILE...
///
/// Each file is one area's (scenarios/kanban.json, ...), or a template's own scenarios (an example folder's
/// `*.scenario.lisp` or `*.scenarios.json`); a folder is every scenarios file in it, the Lisp one of two. A picture
/// with no golden image yet is recorded from this run; --update records them all. Frames that differ are written to
/// --out with a diff (changed pixels in red). Exits with 1 if anything failed.
///
/// With AFFRESCOUI_NO_OPENGL=1 in the environment (CI's macOS and Windows runners, which have no OpenGL 4.1), the
/// scenarios that draw (capture, expect image) are left out, each one named; the others play headless.
///
/// A watchdog guards the start of the windowing system, which on a busy machine has been seen to hang in glfwInit for
/// good: when it isn't up within 120 s (AFFRESCOUI_RUNNER_WATCHDOG, in seconds, changes that), the runner says so and
/// starts again in the same process, with the same arguments and environment plus AFFRESCOUI_RUNNER_RESTARTED=1. A
/// second hang, or a hang on Windows, ends it with exit status 75, which check.py answers by running it once more.

#include "Lenses.hpp" // the host's lens chooser (apps/ui/launcher)
#include "Sculpt.hpp" // the host's Sculpt (apps/ui/launcher)
#include "Style.hpp"   // the host's Style tool, for the scenarios that ask for the host's Toolbox
#include "Toolbox.hpp" // the host's Toolbox
#include "surfaces/Surfaces.hpp"

#include <glad/glad.h>

#include <affresco/Screen.hpp>
#include <affresco/core/Portable.hpp>
#include <affresco/automation/Scenarios.hpp>
#include <affresco/notation/Notation.hpp>
#include <affresco/services/Grants.hpp>

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace {

namespace automation = affresco::automation;

/// The public key of Forge's example catalogue's publisher (examples/forge/lisp/catalog, its README). Its
/// private half was discarded once the catalogue was signed, so nothing more can be signed with it.
constexpr std::string_view examplePublisher = "ed25519:wvzomDMyk9aPCGQCvTzNPugq4saaDmJdO_8LaeLFYQc";

/// A surface that fails: it raises a GL error (surfaces.json shows that nothing else changes).
class BrokenSurface : public affresco::GpuSurface {
public:
	/// Clears to red, then enables a capability that doesn't exist (GL_INVALID_ENUM).
	void render(affresco::SurfaceFrame&) override {
		glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);
		glEnable(GL_RGBA);
	}
};

/// A fresh copy of forge/folder for each scenario, so that one which creates, moves or deletes files changes
/// neither the next one's folder nor the source tree. The copies are removed when the runner ends.
class FolderCopies {
public:
	/// Makes the folder that holds the copies.
	FolderCopies()
	    : base_(std::filesystem::temp_directory_path() /
		        ("affrescoui-runner-" + std::to_string(std::random_device{}()))) {
		std::filesystem::create_directories(base_);
	}
	/// Removes the copies.
	~FolderCopies() {
		std::error_code ignored;
		std::filesystem::remove_all(base_, ignored);
	}
	FolderCopies(const FolderCopies&) = delete;
	FolderCopies& operator=(const FolderCopies&) = delete;
	FolderCopies(FolderCopies&&) = delete;
	FolderCopies& operator=(FolderCopies&&) = delete;
	/// The folder that holds the copies. @return It.
	[[nodiscard]] const std::filesystem::path& base() const noexcept { return base_; }
	/// Copies the folder once more.
	/// @return The copy, named "folder" like the original.
	[[nodiscard]] std::filesystem::path next() {
		const std::filesystem::path copy = base_ / std::to_string(++count_) / "folder";
		std::filesystem::create_directories(copy);
		std::filesystem::copy(AFFRESCOUI_FORGE_FOLDER, copy, std::filesystem::copy_options::recursive);
		return copy;
	}

private:
	std::filesystem::path base_; ///< Where the copies are.
	std::size_t count_ = 0;      ///< How many there are.
};

/// The exit status of a runner whose windowing system hung twice: EX_TEMPFAIL, "try again" (check.py does,
/// once).
constexpr int hungExitStatus = 75;

/// Guards the start of the windowing system: unless disarmed in time, it starts the runner again (once), or
/// ends it with hungExitStatus. It runs on a thread of its own, since the hang it guards against never returns.
class Watchdog {
public:
	/// Arms it.
	/// @param argv The runner's arguments, passed again as they are when it starts again (no shell is involved).
	/// @param leftover A folder of this run's to remove before starting again: a new process makes its own.
	Watchdog(char** argv, std::filesystem::path leftover)
	    : state_(std::make_shared<State>()), program_(programPath(argv[0])), argv_(argv),
	      leftover_(std::move(leftover)) {
		const std::chrono::duration<double> limit(deadlineSeconds());
		// Detached: the runner may end while it waits, and nothing of it outlives the process
		std::thread([state = state_, limit, this] {
			std::unique_lock lock(state->mutex);
			if(state->disarmed.wait_for(lock, limit, [&] { return state->done; })) return;
			restart(limit.count()); // never returns
		}).detach();
	}
	Watchdog(const Watchdog&) = delete;
	Watchdog& operator=(const Watchdog&) = delete;
	Watchdog(Watchdog&&) = delete;
	Watchdog& operator=(Watchdog&&) = delete;
	/// Disarms it, at the end of the run if not before.
	~Watchdog() { disarm(); }

	/// Disarms it: the windowing system is up.
	void disarm() {
		{
			const std::scoped_lock lock(state_->mutex);
			state_->done = true;
		}
		state_->disarmed.notify_all();
	}

private:
	/// What the watchdog thread and the runner share; the thread keeps it alive after the runner lets go.
	struct State {
		std::mutex mutex;                 ///< Guards done.
		std::condition_variable disarmed; ///< Signalled by disarm().
		bool done = false;                ///< Whether it is disarmed.
	};

	/// The deadline: AFFRESCOUI_RUNNER_WATCHDOG's seconds, or 120.
	/// @return It, in seconds.
	static double deadlineSeconds() {
		const std::optional<std::string> text = affresco::environmentVariable("AFFRESCOUI_RUNNER_WATCHDOG");
		if(!text) return 120.0;
		try {
			const double seconds = std::stod(*text);
			return seconds > 0.0 ? seconds : 120.0;
		} catch(const std::exception&) {
			return 120.0;
		}
	}

	/// The runner's own program file, found now, before anything could change the working folder.
	/// @param first argv[0].
	/// @return /proc/self/exe on Linux; elsewhere argv[0] made absolute.
	static std::filesystem::path programPath(const char* first) {
#ifdef __linux__
		static_cast<void>(first);
		return "/proc/self/exe";
#else
		std::error_code ignored;
		return std::filesystem::absolute(first == nullptr ? "" : first, ignored);
#endif
	}

	/// Says the windowing system hung, then starts the runner again or ends it. Called on the watchdog thread
	/// while the runner's own is stuck, so it touches nothing the runner uses but stderr and the leftover folder.
	/// @param seconds The deadline that passed.
	[[noreturn]] void restart(double seconds) const {
		const bool again = affresco::environmentVariable("AFFRESCOUI_RUNNER_RESTARTED") != "1";
		const std::string message = "affrescoui_render_runner: the windowing system didn't start in " +
		                            std::format("{:g}", seconds) + " s (glfwInit hung); " +
		                            (again && canRestart ? "starting again\n" : "giving up\n");
		std::fputs(message.c_str(), stderr);
		std::fflush(stderr);
		std::error_code ignored;
		std::filesystem::remove_all(leftover_, ignored);
#ifndef _WIN32
		if(again) {
			::setenv("AFFRESCOUI_RUNNER_RESTARTED", "1", 1);
			::execv(program_.c_str(), argv_); // returns only when it failed
			std::fputs("affrescoui_render_runner: couldn't start again\n", stderr);
		}
#endif
		std::_Exit(hungExitStatus);
	}

#ifdef _WIN32
	static constexpr bool canRestart = false; ///< Windows has no exec that keeps the process: it gives up.
#else
	static constexpr bool canRestart = true; ///< It starts again with execv.
#endif

	std::shared_ptr<State> state_;                   ///< Shared with the thread.
	[[maybe_unused]] std::filesystem::path program_; ///< The runner's program file (not used on Windows).
	[[maybe_unused]] char** argv_;                   ///< The arguments, as main received them (nor these).
	std::filesystem::path leftover_;                 ///< Removed before starting again.
};

/// Prints a report the way check.py always has: "same", "golden" or "FAILED" per picture, and the failures of
/// the other steps.
/// @param report The report of one file.
/// @param frames Counts the pictures compared or recorded.
/// @return How many failures it has.
std::size_t print(const automation::Report& report, std::size_t& frames) {
	std::size_t failed = 0;
	for(const automation::ScenarioResult& scenario : report.scenarios) {
		for(const automation::Picture& picture : scenario.pictures) {
			++frames;
			if(picture.outcome == automation::Picture::Outcome::Same) std::cout << "same    " << picture.name << '\n';
			else if(picture.outcome == automation::Picture::Outcome::Recorded)
				std::cout << "golden  " << picture.name << '\n';
		}
		for(const automation::Failure& failure : scenario.failures) {
			++failed;
			std::cout << "FAILED  " << scenario.name << (failure.step ? ", step " + std::to_string(failure.step) : "")
			          << ": " << failure.problem << '\n';
		}
	}
	return failed;
}

/// Reads the command line.
/// @param args It, without the program's name.
/// @param options Receives the options.
/// @param files Receives the scenario files.
/// @return Whether it is right (else the usage was printed).
bool readArguments(const std::vector<std::string_view>& args, automation::Options& options,
                   std::vector<std::string>& files) {
	for(std::size_t i = 0; i < args.size(); ++i) {
		const bool valued = args[i] == "--goldens" || args[i] == "--out" || args[i] == "--only";
		if(valued && i + 1 == args.size()) break;
		if(args[i] == "--goldens") options.goldens = args[++i];
		else if(args[i] == "--out") options.output = args[++i];
		else if(args[i] == "--only") options.only.emplace_back(args[++i]);
		else if(args[i] == "--update") options.policy = automation::Goldens::Update;
		else if(const std::filesystem::path given = args[i]; std::filesystem::is_directory(given))
			for(const std::filesystem::path& file : automation::scenariosIn(given)) files.push_back(file.string());
		else files.emplace_back(args[i]);
	}
	if(!files.empty()) return true;
	std::cerr
	    << "usage: affrescoui_render_runner [--goldens DIR] [--out DIR] [--update] [--only NAME] FILE|FOLDER...\n";
	return false;
}

/// Leaves out the scenarios that draw, for a run with no OpenGL, naming each one.
/// @param scenarios The file's scenarios.
/// @return How many it left out.
std::size_t leaveOutPictures(automation::ScenarioFile& scenarios) {
	return std::erase_if(scenarios.scenarios, [](const automation::Scenario& scenario) {
		if(scenario.needsPictures) std::cout << "skipped " << scenario.name << ": it draws; no OpenGL here\n";
		return scenario.needsPictures;
	});
}

/// Plays every file, printing as it goes.
/// @param files The scenario files.
/// @param options How.
/// @return How many failures there were.
/// @throws affresco::DocumentError If a file is malformed.
std::size_t playAll(const std::vector<std::string>& files, const automation::Options& options) {
	std::size_t frames = 0, failed = 0, skipped = 0;
	std::set<std::string, std::less<>> names; // a name is the prefix of its golden images: unique across the files
	for(const std::string& file : files) {
		automation::ScenarioFile scenarios = automation::ScenarioFile::load(file);
		// A second scenario of a name is one failure, and isn't played: the others still are
		std::erase_if(scenarios.scenarios, [&](const automation::Scenario& scenario) {
			if(names.insert(scenario.name).second) return false;
			std::cout << "FAILED  scenario '" << scenario.name << "' is in two files; the second is " << file << '\n';
			++failed;
			return true;
		});
		if(!options.pictures) skipped += leaveOutPictures(scenarios);
		failed += print(automation::run(scenarios, options), frames);
	}
	std::cout << frames << " frames, " << failed << " failed\n";
	if(skipped) std::cout << skipped << " scenarios that draw left out: this run has no OpenGL\n";
	return failed;
}

/// What the host attaches to an app's window here: always the lens chooser and Sculpt (the halo, its bar, drags and
/// handles; no portals); the Toolbox with Style only once a scenario asks for it (the action "test.hostTools"), so
/// that the other scenarios' strip stays as it was drawn.
class HostTools {
public:
	/// Attaches the lens chooser and Sculpt.
	/// @param screen The app's screen; must outlive this.
	/// @param window Its window; must outlive this.
	HostTools(affresco::Screen& screen, affresco::Window& window)
	    : screen_(screen), window_(window),
	      lenses_(
	          screen, window, [&screen](const affresco::Panel& panel) { return screen.collectionAt(panel); },
	          std::filesystem::path{}, false),
	      sculpt_(screen, window) {}

	/// Attaches Style and the host's Toolbox, which offers Lens and Style and keeps no place; again does nothing.
	void offer() {
		if(toolbox_) return;
		style_ = std::make_unique<host::Style>(screen_, window_);
		toolbox_ = std::make_unique<host::Toolbox>(screen_, window_, &lenses_, nullptr, style_.get());
	}

private:
	affresco::Screen& screen_;               ///< The app's screen.
	affresco::Window& window_;               ///< Its window.
	host::Lenses lenses_;                    ///< The lens chooser.
	host::Sculpt sculpt_;                    ///< The tool Sculpt.
	std::unique_ptr<host::Style> style_;     ///< Style, once asked for.
	std::unique_ptr<host::Toolbox> toolbox_; ///< The Toolbox, once asked for; goes before Style.
};

} // namespace

/// Plays the scenario files named by the arguments.
/// @param argc The argument count. @param argv The arguments (see the usage line at the top).
/// @return 0 if everything passed, 1 if anything failed, 2 on bad arguments.
int main(int argc, char** argv) {
	affresco::notation::readJsonDocuments(true); // tests/render/screens are built documents, written down
	try {
		automation::Options options;
		options.policy = automation::Goldens::RecordMissing;
		// As the host grants Forge (examples/forge/lisp/app.lisp): its scenarios see forge/folder open as the workspace, a
		// shell, sh and git, its example catalogue, and no file dialog. No language server or debug adapter is granted:
		// the scenarios mirror their answers.
		const auto copies = std::make_shared<FolderCopies>();
		options.pictures = affresco::environmentVariable("AFFRESCOUI_NO_OPENGL") != "1";
		// Only a run that draws starts the windowing system; the first screen prepared means it is up
		const std::shared_ptr<Watchdog> watchdog =
		    options.pictures ? std::make_shared<Watchdog>(argv, copies->base()) : nullptr;
		options.prepare = [copies, watchdog](affresco::Screen& screen) {
			if(watchdog) watchdog->disarm();
			const std::filesystem::path folder = copies->next();
			screen.services().allowChosenRoot("workspace");
			screen.services().addRoot("workspace", folder);
			for(const char* program : {"shell", "sh", "git"}) // a machine without one runs its scenarios without it
				static_cast<void>(affresco::services::grantProgram(screen.services(), program));
			screen.features().trustPublisher(examplePublisher);
			screen.features().addCatalog(std::filesystem::path(AFFRESCOUI_FORGE_DIRECTORY) / "catalog" / "index.json");
			// The example surfaces at a fixed time, and one that fails (surfaces.json)
			examples::registerSurfaces(screen, 1.25);
			screen.registerSurface("broken", [] { return std::make_unique<BrokenSurface>(); });
			// The inspector's overlay (inspector.json), without its times so that each picture is the same
			screen.onAction("inspector:on", [&screen](affresco::Panel&) { screen.setInspector(true, false); });
		};
		// As the host does for an app's window: Mod+Shift+L over a collection opens the lens chooser (no hover mark, no
		// file), and the tool Sculpt halos and moves its parts (no portals, so its bar has no Cut out); a scenario that runs "test.hostTools" gets the host's Toolbox with Style too (HostTools)
		options.attach = [](affresco::Screen& screen, affresco::Window& window) -> std::shared_ptr<void> {
			auto tools = std::make_shared<HostTools>(screen, window);
			screen.onAction("test.hostTools", [weak = std::weak_ptr<HostTools>(tools)](affresco::Panel&) {
				if(const std::shared_ptr<HostTools> held = weak.lock()) held->offer();
			});
			return tools;
		};
		std::vector<std::string> files;
		if(!readArguments(std::vector<std::string_view>(argv + 1, argv + argc), options, files)) return 2;
		return playAll(files, options) ? EXIT_FAILURE : EXIT_SUCCESS;
	} catch(const std::exception& error) {
		std::cerr << "affrescoui_render_runner: " << error.what() << '\n';
	} catch(...) { // nothing else is thrown, but nothing may leave main
		std::cerr << "affrescoui_render_runner: failed\n";
	}
	return EXIT_FAILURE;
}
