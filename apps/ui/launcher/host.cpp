/// @file
/// affrescoui_launcher: runs an app, a folder of files with an app.json, and lets other programs change it
/// while it runs.
//
//   affrescoui_launcher [APP] [--socket DIR] [--data DIR] [--mode default|acceptEdits|plan] [--auto-accept]
//               [--plugin changes.json ...] [--usage] [--folder DIR] [--allow NAME[=PROGRAM ARG...] ...] [--ask TEXT]
//               [--apps DIR] [--grant KEY ...] [--nrepl [PORT]] [--device-site DIR]
//   affrescoui_launcher --permissions APP
//   affrescoui_launcher --join LINK
//
// APP is an app's folder, its app.json, or a screen file (SCREEN_FORMAT.md, "Apps: app.json"): a screen that is the
// entry of the app in its folder opens that app; any other is opened bare, and its manifest declares what it uses.
// The app's history, state and data are kept by its id in --data DIR (default $AFFRESCOUI_DATA_DIR, else
// ~/.affrescoui): <DIR>/apps/<id>. It may use nothing its app.json declares (connections' origins, folders,
// programs, sound) until the person allows it: the host asks in a window of its own the first time, for this app only,
// and remembers the answer (<DIR>/apps/<id>/grants.json); --permissions APP forgets it. --grant KEY allows one for
// this run ("network:https://api.example.com", "folder:workspace:write", "program:git", "audio"); a screenshot asks
// nothing, and allows only those. What the screen uses and the manifest doesn't declare is never allowed.
//
// The window only renders: it has no idea where changes come from. Programs connect over two local sockets in DIR
// (the screen's own "channels" too, with its "channels" capability: confined to DIR, so only to this host)
// (default $AFFRESCOUI_SOCKET_DIR, else /tmp/affrescoui-<uid>, or %LOCALAPPDATA%\affrescoui\sockets on Windows):
//   studio.sock   a reviewing client: author "studio", which the templates let review changes
//   agent.sock    an AI agent's MCP server (affrescoui mcp): author "agent", whose changes wait for review
// The person reviews an agent's changes in the app's own assistant (examples/shared/addons/assistant). When the
// AffrescoUI Launcher's Settings set up a provider of intelligence (<data DIR>/intelligence.json, the key in the
// system's keychain) and the person allowed the app's "assistant" capability, the host also runs an agent of its own,
// connected as author "agent" like an MCP one, that answers the assistant with it (modules/ui/intelligence); only the
// last agent connected answers a request. The Launcher's host alone gets the settings' natives, and no agent.
// For tests only, AFFRESCOUI_KEYS=memory keeps the keys in the host's memory instead of the system's keychain, and
// AFFRESCOUI_PROVIDERS=all lets the agent use the providers the Launcher's Settings hide.
// --ask TEXT opens the assistant and sends TEXT as the person's first request once the window is up.
// What each author may do is up to the screen's "permissions"; --auto-accept is --mode acceptEdits, for this run only.
// A plugin is applied once: the history remembers it.
// --usage counts how the screen is used (VERSION_CONTROL.md, "Usage"), on this device and only once the person agreed,
// asked once on the terminal. --folder DIR gives the services the folder "workspace" without asking; --allow grants
// them a program: a name on the PATH, "shell" (the login shell) or "git" (the source control commands only), or
// NAME=PROGRAM ARG...
// Without an app, the host opens the Launcher (examples/launcher), which lists the apps and opens them, and grants it
// what it needs (grantLauncher()): the examples folder to read, the person's apps folder ("apps": --apps DIR, else
// AffrescoUI in the home folder) and the sibling programs, each app opened with --data DIR and a socket folder of its
// own in DIR. The Launcher opens each app in this process, as a window of its own beside the others (one icon in the
// Dock, as an editor's windows), each a host::Session with its own grants, data, sockets and assistant; an app open
// already comes to the front instead. Closing an app's window closes the app; the process ends with its last window.
// Every template has a folder in examples (examples/README.md): the Kanban board is examples/flow.
// --join LINK opens an app that runs on another computer (Joined.hpp): LINK is what that computer's "Open on another
// device" copies, which works once, for two minutes. The Launcher's "Join a running app" asks for one.
// Mod+Shift+Y opens "Open on another device" (Devices.hpp): a code and a link that open the app on the person's phone,
// or on another computer, on the same network. Nothing listens before that press. --device-site DIR names the browser
// build it gives the phone (web/README.md, "On your phone"); without it, the one in device-site beside the program, or
// in the source tree.
// --nrepl [PORT] lets an nREPL client (CIDER, Calva, Conjure) evaluate Lisp into an app written as a program
// (Screen::listenEditor(), SECURITY.md, "Editors (nREPL)"): it listens on 127.0.0.1 only, on PORT or any free port,
// writes the port into .nrepl-port in the app's folder while it runs, and the person says yes in the app to each
// connection before it reaches anything. Only this switch turns it on; it needs an app (the Launcher takes no
// editor), and does nothing in a screenshot or in the browser.

#include "Assets.hpp"
#include "HostOptions.hpp"
#include "HostScreens.hpp"
#ifdef __EMSCRIPTEN__
#include "Mirror.hpp"
#include "Page.hpp"
#else
#include "Joined.hpp"
#endif
#include "Opened.hpp"
#include "Permissions.hpp"
#include "Session.hpp"
#ifndef __EMSCRIPTEN__
#include "Tiles.hpp"
#endif

#include <affresco/PackagesProvider.hpp>
#include <affresco/affresco.hpp>
#include <affresco/format/App.hpp>
#ifdef __EMSCRIPTEN__
#include <affresco/html/PageView.hpp>
#endif
#include <affresco/notation/Notation.hpp>
#include <affresco/services/Grants.hpp>
#include <affresco/speech/Speech.hpp>

#include <algorithm>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using host::Allowed;
using host::Decisions;
using host::environmentHas;
using host::Opened;
using host::Options;

/// The catalogue the Launcher lists (catalogue/README.md): the one shipped beside the examples (or --catalogue
/// DIR), its index signed by the release key built into this program (AFFRESCOUI_CATALOGUE_KEY, empty in a
/// development build, which so trusts no catalogue). --trust-unsigned-catalogue reads DIR's index unsigned, saying so.
/// @param options The command line.
/// @param examples The examples' folder: the shipped catalogue is beside it.
/// @return The catalogue, its folder empty for none.
/// @throws std::runtime_error If --trust-unsigned-catalogue comes without --catalogue DIR.
affresco::PackagesCatalogue launcherCatalogue(const Options& options, const std::filesystem::path& examples) {
	affresco::PackagesCatalogue catalogue;
	if(options.trustUnsignedCatalogue) {
		if(options.catalogue.empty())
			throw std::runtime_error("--trust-unsigned-catalogue reads the folder --catalogue DIR names: pass it too");
		std::cerr << "warning: the catalogue in " << options.catalogue.string()
		          << " is read without a signature (--trust-unsigned-catalogue): what it lists is unchecked\n";
		catalogue.folder = std::filesystem::absolute(options.catalogue);
		catalogue.trustUnsigned = true;
		return catalogue;
	}
	const std::string_view key = AFFRESCOUI_CATALOGUE_KEY;
	if(key.empty()) {
		if(!options.catalogue.empty())
			std::cerr << "warning: this build trusts no catalogue's key, so --catalogue is ignored: a development "
			             "build reads one with --trust-unsigned-catalogue\n";
		return catalogue;
	}
	const std::filesystem::path folder =
	    options.catalogue.empty() ? examples.parent_path() / "catalogue" : std::filesystem::absolute(options.catalogue);
	std::error_code error;
	if(!std::filesystem::is_regular_file(affresco::notation::namedDocument(folder, "index"), error)) return catalogue;
	catalogue.folder = folder;
	catalogue.trusted = {std::string(key)};
	return catalogue;
}

/// Grants the Launcher (the screen the host opens without a file) what it uses: the examples folder to read
/// ("examples"), the person's apps folder ("apps", made if missing), and the sibling programs that open the apps
/// ("affresco", detached: each with --data DIR and a socket folder of its own in DIR; Grants.hpp, grantAppPrograms),
/// which this process opens itself, each app a window of its own (@p handle), the packages service on both folders,
/// installing into the apps folder (PackagesProvider.hpp) and listing the catalogue (launcherCatalogue()), and the
/// file dialogs that save and open a package.
/// @param screen The Launcher's screen.
/// @param options The command line.
/// @param handle Opens an app the grant's rule let through in this process; a run it leaves (`reveal`) starts.
/// @throws std::runtime_error If the apps folder can't be made.
void grantLauncher(affresco::Screen& screen, const Options& options, affresco::services::ProcessHandler handle) {
	namespace services = affresco::services;
	const std::filesystem::path examples = assetsDirectory();
	screen.services().addRoot("examples", examples, true);
	const std::filesystem::path apps = appsFolder(options);
	if(apps.empty()) throw std::runtime_error("no home folder for the apps: pass --apps DIR");
	std::filesystem::create_directories(apps);
	if(services::rootsOverlap(apps, examples)) // the apps folder is written: never the examples, nor above them
		throw std::runtime_error("the apps folder (" + apps.string() + ") and the examples (" + examples.string() +
		                         ") overlap: pass --apps DIR, a folder outside the examples that doesn't hold them");
	screen.services().addRoot("apps", apps);
	services::AppPrograms programs;
	programs.folder = programFile().parent_path();
	programs.programs = {{"affrescoui_launcher", true, true}};
	programs.roots = {{"examples", examples}, {"apps", apps}};
	programs.dataDirectory = std::filesystem::absolute(options.dataDir);
	programs.socketDirectory = std::filesystem::absolute(options.socketDir);
	programs.reveal = true;
	programs.handle = std::move(handle);
	if(const auto refused = services::grantAppPrograms(screen.services(), "affresco", std::move(programs)))
		throw std::runtime_error("the Launcher's programs: " + *refused);
	affresco::PackagesGrant packages;
	packages.roots = {{"examples", examples}, {"apps", apps}};
	packages.writable = "apps";
	packages.dataDirectory = std::filesystem::absolute(options.dataDir);
	packages.catalogue = launcherCatalogue(options, examples);
	screen.services().add(affresco::makePackagesProvider(std::move(packages)));
	screen.allowFileDialogs(true);
}

/// Whether an app's manifest declares a capability.
/// @param app The manifest.
/// @param key The capability's key.
/// @return Whether it does.
bool declares(const affresco::format::AppManifest& app, std::string_view key) {
	return std::ranges::any_of(app.capabilities, [&](const auto& capability) { return capability.key() == key; });
}

/// Says on the terminal what the app uses that its manifest doesn't declare, and refuses a --grant of a
/// capability it doesn't declare.
/// @param opened The app.
/// @param options The command line: its --grant keys.
/// @throws std::runtime_error If --grant names a capability the app doesn't declare.
void checkDeclared(const Opened& opened, const Options& options) {
	const affresco::format::AppManifest& app = opened.manifest;
	for(const std::string& key : opened.undeclared)
		std::cerr << "affrescoui_launcher: " << app.id << " uses " << key << ", which its app.json doesn't declare: it "
		          << "isn't allowed\n";
	for(const std::string& key : options.grants)
		if(!declares(app, key))
			throw std::runtime_error("--grant " + key + ": not a capability " + app.id + " declares");
}

/// The capabilities the person hasn't decided about, nor --grant allowed for this run.
/// @param app The manifest.
/// @param decisions What the person decided before.
/// @param grants The --grant keys.
/// @return Them, in the manifest's order. Unused in a page, which asks when the app first uses one.
[[maybe_unused]] std::vector<affresco::format::AppCapability> undecided(const affresco::format::AppManifest& app,
                                                                        const Decisions& decisions,
                                                                        const std::vector<std::string>& grants) {
	std::vector<affresco::format::AppCapability> asked;
	for(const affresco::format::AppCapability& capability : app.capabilities)
		if(!decisions.contains(capability.key()) && std::ranges::find(grants, capability.key()) == grants.end())
			asked.push_back(capability);
	return asked;
}

/// The keys allowed: those the person allowed that the manifest declares, and --grant for this run.
/// @param app The manifest.
/// @param decisions What the person decided.
/// @param grants The --grant keys.
/// @return Them.
Allowed allowedBy(const affresco::format::AppManifest& app, const Decisions& decisions,
                  const std::vector<std::string>& grants) {
	Allowed allowed(grants.begin(), grants.end());
	for(const auto& [key, yes] : decisions)
		if(yes && declares(app, key)) allowed.insert(key);
	return allowed;
}

/// Forgets what the person decided about an app (--permissions): it asks again the next time it opens.
/// @param options The command line.
/// @return The exit status.
/// @throws std::exception If the app can't be read.
int forgetPermissions(const Options& options) {
	const Opened opened = host::locate(options.forget);
	std::filesystem::remove(host::grantsFile(options.dataDir, opened.manifest.id, opened.location));
	std::cout << "affrescoui_launcher: " << opened.manifest.name << " asks again for what it uses when it opens\n";
	return EXIT_SUCCESS;
}

/// The place an app is known by while it is open, so that opening it again finds it: its folder or bare screen,
/// resolved.
/// @param opened The app.
/// @return The place.
std::filesystem::path placeOf(const Opened& opened) {
	std::error_code error;
	const std::filesystem::path absolute = std::filesystem::absolute(opened.location, error);
	const std::filesystem::path place = std::filesystem::weakly_canonical(absolute, error);
	return error ? opened.location : place;
}

/// The apps this process has open, each a host::Session in a window of the one Application: the one named on the
/// command line, or the Launcher and the apps it opens. An app's window closing closes the app (the Launcher's
/// only hides, so its session stays). Before an app opens, it asks the person in a window of its own for what the
/// app's manifest declares and the person has not decided yet (PermissionPrompt), unless in a screenshot. Main
/// thread only.
class Host {
public:
	/// Watches the application's windows close, and the person open it again (the Dock).
	/// @param application The application; outlives this.
	explicit Host(affresco::Application& application) : application_(application) {
		closedHook_ = application_.onWindowClosed.connect([this](affresco::Window& window) { closed(window); });
		reopenHook_ = application_.onReopen.connect([this] { reopened(); });
	}
	/// Closes every app, then every prompt.
	~Host() {
		application_.onWindowClosed.disconnect(closedHook_);
		application_.onReopen.disconnect(reopenHook_);
#ifndef __EMSCRIPTEN__
		tiles_.reset(); // before the screens it draws and the Launcher it draws for
#endif
		sessions_.clear();
		prompts_.clear();
#ifndef __EMSCRIPTEN__
		joined_.clear();
#endif
	}

	Host(const Host&) = delete;            ///< It owns windows.
	Host& operator=(const Host&) = delete; ///< It owns windows.
	Host(Host&&) = delete;                 ///< Its windows' callbacks hold it.
	Host& operator=(Host&&) = delete;      ///< Its windows' callbacks hold it.

	/// Opens an app, or the Launcher, after asking the person for what it uses if they have not decided: an app
	/// open already, or waiting for the person's answer, comes to the front instead (with --ask, the request goes to
	/// its assistant).
	/// @param opened The app (locate()).
	/// @param options Its command line.
	/// @throws std::exception If --grant names a capability the app doesn't declare, its decisions can't be read,
	/// or it can't be opened.
	void open(const Opened& opened, const Options& options) {
		const std::filesystem::path place = placeOf(opened);
		if(const auto found = sessions_.find(place); found != sessions_.end()) {
			found->second->show(); // a window hidden while its portals live comes back too
			if(!options.ask.empty()) found->second->ask(options.ask);
			return;
		}
		if(const auto found = prompts_.find(place); found != prompts_.end()) {
			found->second->window().focus();
			return;
		}
		// The Launcher is the host's own: it gets what it uses (grantLauncher()); an app what the person allows
		if(options.file.empty()) return start(place, opened, options, {});
		checkDeclared(opened, options);
		const std::filesystem::path file = host::grantsFile(options.dataDir, opened.manifest.id, opened.location);
		Decisions decisions = host::loadDecisions(file);
#ifdef __EMSCRIPTEN__ // a page asks about what it can give, when the app first uses it (start())
		const std::vector<affresco::format::AppCapability> asked;
#else
		const std::vector<affresco::format::AppCapability> asked =
		    undecided(opened.manifest, decisions, options.grants);
#endif
		if(asked.empty() || environmentHas("AFFRESCOUI_SCREENSHOT")) // never asked in a screenshot
			return start(place, opened, options, allowedBy(opened.manifest, decisions, options.grants));
		const std::filesystem::path prompt =
		    host::hostScreenFile(assetsDirectory() / "shared" / "host", "permissions", opened.entry);
		const auto answered = [this, place, opened, options, file, decisions](Decisions answer) mutable {
			prompts_.erase(place); // its window goes
			auto openAnswered = [this, place, opened, options, file, decisions, answer]() mutable {
				try {
					if(!answer.empty()) {
						decisions.merge(answer);
						host::saveDecisions(file, decisions);
					}
					start(place, opened, options, allowedBy(opened.manifest, decisions, options.grants));
				} catch(const std::exception& error) {
					report(error);
				}
			};
#ifdef __EMSCRIPTEN__ // the page has one canvas, the prompt's until its window is destroyed, after this task
			application_.post(std::move(openAnswered));
#else
			openAnswered();
#endif
		};
		prompts_.emplace(
		    place, std::make_unique<host::PermissionPrompt>(application_, opened.manifest, asked, prompt, answered));
	}

#ifndef __EMSCRIPTEN__
	/// Opens the window that joins an app of another computer, or brings the one waiting for a link to the front.
	/// @param link The link to join with at once (--join), or empty for the person to paste one.
	/// @throws std::exception If the window can't be opened.
	void join(const std::string& link) {
		const auto waiting = std::ranges::find_if(joined_, [](const auto& joined) { return joined->waiting(); });
		if(waiting != joined_.end() && link.empty()) return (*waiting)->show();
		const std::filesystem::path assets = assetsDirectory() / "shared";
		joined_.push_back(std::make_unique<host::Joined>(
		    application_, host::hostScreenFile(assets / "host", "join", {}), assets / "fonts", link));
	}
#endif

	/// Whether an app the person waited for (after a prompt, or opened by the Launcher) failed to open.
	[[nodiscard]] bool failed() const noexcept { return failed_; }

private:
	/// Opens an app's session.
	/// @param place The place it is known by (placeOf()).
	/// @param opened The app.
	/// @param options Its command line.
	/// @param allowed What it may use.
	/// @throws std::exception If it can't be opened.
	void start(const std::filesystem::path& place, const Opened& opened, const Options& options,
	           const Allowed& allowed) {
		const bool launcher = options.file.empty();
		host::Session::GrantOwn grantOwn;
#ifdef __EMSCRIPTEN__ // each app of the site is a page of its own
		if(launcher) grantOwn = host::givePageOpen;
#else
		if(launcher)
			grantOwn = [this, &options](affresco::Screen& screen) {
				grantLauncher(screen, options,
				              [this](const affresco::services::ProcessRun& run) { return handle(run); });
				giveJoin(screen);
			};
#endif
		auto session = std::make_unique<host::Session>(application_, opened, options, allowed, grantOwn, portalCount_);
		if(launcher) {
			launcher_ = place;
			deviceSite_ = options.deviceSite;
			application_.setIconWindow(session->window()); // the Dock shows the Launcher's icon, whatever app opens
		}
#ifndef __EMSCRIPTEN__
		if(launcher) // the Launcher shows the tile of each app it opens
			tiles_ = std::make_unique<host::Tiles>(session->screen(), session->window());
		else if(tiles_ && !opened.manifest.id.empty())
			tiles_->add(opened.manifest.id, session->screen(), opened.entry.parent_path());
#else
		if(!launcher)
			host::askOnFirstUse(session->screen(), session->window(), opened.manifest,
			                    host::grantsFile(options.dataDir, opened.manifest.id, opened.location));
		host::pageOpened();
#endif
		sessions_.emplace(place, std::move(session));
	}

#ifndef __EMSCRIPTEN__
	/// Gives the Launcher `devices.join`, which opens the window that joins an app of another computer. Only the
	/// person's own press may: no step, agent, peer or timer. The Launcher neither gives nor sees the link.
	/// @param screen The Launcher's screen.
	void giveJoin(affresco::Screen& screen) {
		screen.onCall("devices.join", [this, &screen](const std::string&) {
			if(!screen.personPressing())
				throw std::runtime_error("only the person's own click or key joins an app of another computer");
			application_.post([this] {
				try {
					join({});
				} catch(const std::exception& error) {
					report(error);
				}
			});
			return std::string("null");
		});
	}
#endif

	/// Opens an app the Launcher asked for in this process (the app-programs grant's handler), once the grant's
	/// rule checked it: the arguments are those it gives the program (the app, `--ask TEXT`, its own `--data` and
	/// `--socket` folders). Read now, so the Launcher hears what is wrong; opened from a posted task, outside the
	/// Launcher's own callbacks.
	/// @param run The run, shaped.
	/// @return Whether it is this program's: false for another (`reveal`'s file manager), which starts.
	/// @throws std::runtime_error If the arguments aren't an app to open.
	/// @throws affresco::ScreenError If the app can't be read.
	bool handle(const affresco::services::ProcessRun& run) {
		if(run.program.stem() != programFile().stem()) return false;
		std::vector<const char*> argv{"affrescoui_launcher"};
		for(const std::string& argument : run.arguments) argv.push_back(argument.c_str());
		std::ostringstream usage;
		std::optional<Options> options = host::parseArguments(static_cast<int>(argv.size()), argv.data(), usage);
		if(!options || options->file.empty()) throw std::runtime_error("not an app to open");
		options->deviceSite = deviceSite_;
		Opened opened = host::locate(options->file, options->client);
		application_.post([this, opened = std::move(opened), options = *options] {
			try {
				open(opened, options);
			} catch(const std::exception& error) {
				report(error);
			}
		});
		return true;
	}

	/// Closes the app whose window closed; the Launcher's session stays, hidden.
	/// @param window The window.
	void closed(affresco::Window& window) {
#ifndef __EMSCRIPTEN__
		std::erase_if(joined_, [&](const auto& joined) { return joined->closed(window); });
#endif
		const auto found =
		    std::ranges::find_if(sessions_, [&](const auto& open) { return &open.second->window() == &window; });
		if(found == sessions_.end() || found->first == launcher_) return; // a changes window, a second window
#ifndef __EMSCRIPTEN__
		if(tiles_) tiles_->remove(found->second->screen()); // its tile goes with it
#else
		host::pageClosed();
#endif
		sessions_.erase(found);
	}

	/// Shows the Launcher again if its window was closed, and the apps' windows hidden while their portals live,
	/// when the person clicks the Dock icon.
	void reopened() {
		for(const auto& [place, session] : sessions_)
			if(session->portals() != nullptr && session->portals()->mainHidden()) session->show();
		const auto found = sessions_.find(launcher_);
		if(!launcher_.empty() && found != sessions_.end() && found->second->window().shouldClose())
			found->second->window().focus();
	}

	/// Says on the terminal why an app didn't open, and remembers it (failed()).
	/// @param error Why.
	void report(const std::exception& error) {
		std::cerr << "affrescoui_launcher: " << error.what() << '\n';
#ifdef __EMSCRIPTEN__
		host::pageFailed(error.what());
#endif
		failed_ = true;
	}

	affresco::Application& application_;  ///< The application.
	affresco::Connection closedHook_ = 0; ///< On its onWindowClosed.
	affresco::Connection reopenHook_ = 0; ///< On its onReopen.
	/// The prompts waiting for the person, by the place of their app.
	std::map<std::filesystem::path, std::unique_ptr<host::PermissionPrompt>> prompts_;
	host::PortalCount portalCount_; ///< The portals the apps have open, which the limits count across them.
	/// The apps open, by their place (placeOf()).
	std::map<std::filesystem::path, std::unique_ptr<host::Session>> sessions_;
	std::filesystem::path launcher_;   ///< The Launcher's place, if it is open.
	std::filesystem::path deviceSite_; ///< The Launcher's --device-site, which the apps it opens share.
#ifndef __EMSCRIPTEN__
	std::unique_ptr<host::Tiles> tiles_;                ///< The open apps' tiles, while the Launcher is open.
	std::vector<std::unique_ptr<host::Joined>> joined_; ///< The apps of other computers, joined or about to be.
#endif
	bool failed_ = false; ///< See failed().
};

/// Shows the app named on the command line, or the Launcher and the apps it opens, until the last window closes.
/// @param options The command line.
/// @return The exit status: EXIT_FAILURE too if an app the person waited for failed to open.
/// @throws std::exception If the app, a plugin or a socket can't be opened.
int run(const Options& options) {
#ifndef __EMSCRIPTEN__
	if(!options.join.empty()) { // an app of another computer, alone
		affresco::Application app;
		Host host(app);
		host.join(options.join);
		return app.run();
	}
#endif
	const Opened opened = host::locate(options.file, options.client);
#ifdef __EMSCRIPTEN__
	affresco::Application app(affresco::html::applicationOptions());
	const affresco::html::PageView page(app); // the page's elements, where it asked for them (web/view.js)
#else
	affresco::Application app;
#endif
	Host host(app);
	host.open(opened, options);
	const int status = app.run();
	return host.failed() ? EXIT_FAILURE : status;
}

} // namespace

/// Opens the app named on the command line, or the Launcher, or forgets an app's permissions (--forget).
/// @param argc The number of arguments. @param argv The arguments.
/// @return The exit status: 2 for wrong arguments, 1 on an error.
int main(int argc, char** argv) { // NOLINT(misc-const-correctness): main's own signature
	// On macOS the microphone runs in a second process, this same program: then it is no host
	if(const std::optional<int> helper = affresco::speech::runHelper(argc, argv)) return *helper;
	try {
#ifdef __EMSCRIPTEN__ // a phone's page: the app of the computer that gave it out (web/device.html)
		if(argc == 2 && std::string_view(argv[1]) == "--mirror") return host::runMirror();
#endif
		const std::optional<Options> options = host::parseArguments(argc, argv, std::cerr);
		if(!options) return 2;
		if(options->editor && options->file.empty() && options->forget.empty()) {
			std::cerr << "affrescoui_launcher: --nrepl needs an app: the Launcher itself takes no editor\n";
			return 2;
		}
		return options->forget.empty() ? run(*options) : forgetPermissions(*options);
	} catch(const std::exception& error) {
		std::cerr << "affrescoui_launcher: " << error.what() << '\n';
#ifdef __EMSCRIPTEN__
		host::pageFailed(error.what());
#endif
		return 1;
	}
}
