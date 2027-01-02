/// @file
/// host::Session: one app open in affrescoui_launcher's window, with its grants, assistant, changes window and peers.

#include "Session.hpp"
#include "Assets.hpp"
#ifndef __EMSCRIPTEN__
#include "DevicesLink.hpp"
#endif
#include "HostScreens.hpp"
#include "SocketDir.hpp"

#include <affresco/automation/Scenarios.hpp>
#include <affresco/format/Locale.hpp>
#include <affresco/intelligence/Settings.hpp>
#include <affresco/net/SignIn.hpp>
#include <affresco/services/Grants.hpp>
#include <affresco/speech/Speech.hpp>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <format>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace host {

namespace {

/// Lets a proposal's evidence play the screen's scenarios (affresco::automation::scenariosBeside()) on the proposal:
/// those that draw no picture, headless, on a screen connected to nobody.
/// @param screen The screen.
/// @param file Its file.
void checkScenariosForEvidence(affresco::Screen& screen, const std::filesystem::path& file) {
	const std::optional<std::filesystem::path> beside = affresco::automation::scenariosBeside(file);
	if(!beside) return;
	screen.setScenarioCheck([scenarios = *beside](const std::string& document) {
		namespace automation = affresco::automation;
		affresco::json results = affresco::json::array();
		try {
			const automation::ScenarioFile loaded = automation::ScenarioFile::load(scenarios);
			automation::Options options;
			options.document = document;
			options.pictures = false;
			for(const automation::Scenario& scenario : loaded.scenarios)
				if(!scenario.needsPictures) options.only.push_back(scenario.name);
			if(options.only.empty()) return results.dump();                     // all of them draw
			const automation::Report report = automation::run(loaded, options); // named: the loop outlives a temporary
			for(const automation::ScenarioResult& result : report.scenarios) {
				std::string message;
				for(const automation::Failure& failure : result.failures)
					message +=
					    (message.empty() ? "" : "; ") + std::format("step {}: {}", failure.step, failure.problem);
				results.push_back({{"name", result.name}, {"passed", result.passed()}, {"message", message}});
			}
		} catch(const std::exception& error) { // the scenarios file itself is malformed
			results = {{{"name", scenarios.filename().string()}, {"passed", false}, {"message", error.what()}}};
		}
		return results.dump();
	});
}

/// Applies the --plugin change sets, skipping those the screen's history already has from an earlier start.
/// @param screen The screen.
/// @param plugins The change set files, in order.
/// @throws std::runtime_error If one can't be read or applied.
void applyPlugins(affresco::Screen& screen, const std::vector<std::string>& plugins) {
	for(const std::string& plugin : plugins) {
		const std::ifstream in(plugin);
		std::stringstream text;
		text << in.rdbuf();
		std::string error;
		if(in && screen.hasImported(text.str())) {
			std::cerr << "plugin already applied: " << plugin << '\n';
			continue;
		}
		if(!in || !screen.importChanges(text.str(), &error))
			throw std::runtime_error(std::format("{}: {}", plugin, error));
		std::cerr << "plugin applied: " << plugin << " (revision " << screen.revision() << ")\n";
	}
}

/// Switches usage summaries on with --usage, asking the person once, on the terminal, the first time: without a
/// terminal to ask on, or without a "yes", nothing is counted.
/// @param screen The screen.
void enableUsage(affresco::Screen& screen) {
#ifdef _WIN32
	const bool terminal = _isatty(_fileno(stdin)) != 0;
#else
	const bool terminal = isatty(STDIN_FILENO) != 0;
#endif
	if(!screen.usageConsented() && terminal) {
		std::cerr
		    << "affrescoui_launcher: count how this screen is used (which controls run and fail, which screens are "
		       "visited; ids, counts and times only, kept on this device for 30 days)? [y/N] ";
		std::string answer;
		std::getline(std::cin, answer);
		if(answer == "y" || answer == "yes") screen.giveUsageConsent();
	}
	screen.setUsageEnabled(true);
	if(!screen.usageConsented()) std::cerr << "affrescoui_launcher: usage summaries stay off: no consent\n";
}

/// Gives the screen the assistant's agent, when the person allowed the app the `assistant` capability (it
/// answers with the provider set up then, or says none is); the Launcher (the screen opened without a file) gets the
/// settings' natives instead, never the agent: the screen that holds the provider, its key and the grants to the
/// person's folders has no agent.
/// Every screen gets how much of a change the person sees (registerAssistantView()), with or without the agent.
/// @param assistant The app's agent.
/// @param screen The screen.
/// @param options The command line.
/// @param allowed What the person allowed the app.
void startAssistant(affresco::intelligence::HostAssistant& assistant, affresco::Screen& screen, const Options& options,
                    const Allowed& allowed) {
	affresco::intelligence::registerAssistantView(screen, options.dataDir); // read by any app, set by the person
	if(options.file.empty()) {
		assistant.enableSettings(screen); // only the Launcher may change the provider
		return;
	}
	if(allowed.contains("assistant")) assistant.attach(screen);
}

/// Gives the screen what recognises speech, when the person allowed the app the `microphone` capability: the local
/// server set in the Launcher's Settings, or else the system's own recogniser. Never in a hidden run or one whose
/// sound goes nowhere (scenarios and checks), which must not reach the person's microphone.
/// @param screen The screen.
/// @param application The application, which runs what the recogniser tells.
/// @param options The command line.
/// @param allowed What the person allowed the app.
void giveSpeech(affresco::Screen& screen, affresco::Application& application, const Options& options,
                const Allowed& allowed) {
	if(!allowed.contains("microphone") || environmentHas("AFFRESCOUI_HIDDEN") ||
	   environmentHas("AFFRESCOUI_AUDIO_OUTPUT"))
		return;
	affresco::speech::RecogniserOptions recogniser;
	recogniser.server = [dataDir = options.dataDir] {
		return affresco::intelligence::Settings::load(dataDir).speech; // set at any time, in the Launcher
	};
	recogniser.helper = programFile(); // main() runs it as the helper
	screen.setSpeech(affresco::speech::createRecogniser(application, std::move(recogniser)));
}

/// Opens the app's screen, with its history, state and data in the data folder.
/// @param opened The app.
/// @param options The command line.
/// @param history Where its history is kept.
/// @return The screen.
/// @throws affresco::ScreenError If it can't be opened.
affresco::Screen openScreen(const Opened& opened, const Options& options, affresco::Screen::History history) {
	affresco::Screen screen = opened.app ? affresco::Screen::fromApp(opened.location, options.dataDir, history)
	                                     : affresco::Screen::fromFile(opened.location, options.dataDir, history);
	screen.setPlaceholderTypes(true); // custom types of other apps show as plain panels
	const affresco::json document = affresco::json::parse(screen.documentJson());
	const affresco::json connections = document.value("connections", affresco::json::object());
	if(!environmentHas("AFFRESCOUI_HIDDEN") &&
	   std::ranges::any_of(connections, [](const affresco::json& one) { return one.contains("server"); })) {
		affresco::net::SignInOptions kept; // a client of a server comes back signed in; two clients are two sign-ins
		kept.store = affresco::net::systemSecretStore("AffrescoUI");
		kept.application = affresco::net::applicationAt(opened.manifest.id, opened.location);
		screen.setSignInOptions(std::move(kept));
	}
	return screen;
}

/// The app's lens chooser, its choices kept in the data folder (lensesFile()).
/// The mark that leads to it stays off in hidden runs (AFFRESCOUI_HIDDEN: scenarios and checks).
/// @param screen The app's screen, with its window.
/// @param window Its window.
/// @param opened The app.
/// @param options The command line.
/// @return The chooser.
std::unique_ptr<Lenses> openLenses(affresco::Screen& screen, affresco::Window& window, const Opened& opened,
                                   const Options& options) {
	return std::make_unique<Lenses>(
	    screen, window, [&screen](const affresco::Panel& panel) { return screen.collectionAt(panel); },
	    lensesFile(options.dataDir, opened.manifest.id, opened.location), // where its grants are
	    !environmentHas("AFFRESCOUI_HIDDEN"));
}

/// The app's form chooser, with the person's pin kept beside its lenses (formsFile()): the screen's forms as they
/// are now, the one shown, and pinning one (Screen::setForm()).
/// @param screen The app's screen.
/// @param window Its window.
/// @param opened The app.
/// @param options The command line (its data folder).
/// @return It.
std::unique_ptr<Forms> openForms(affresco::Screen& screen, affresco::Window& window, const Opened& opened,
                                 const Options& options) {
	Forms::Link link{[&screen] { return formsOf(screen.forms()); }, [&screen] { return screen.form(); },
	                 [&screen](const std::string& name) { return screen.setForm(name); },
	                 [&screen] { return screen.pinnedForm(); },
	                 [&screen](std::function<void()> changed) { screen.onFormChanged(std::move(changed)); }};
	return std::make_unique<Forms>(
	    window, std::move(link),
	    formsFile(options.dataDir, opened.manifest.id, opened.location)); // where its grants are
}

#ifndef __EMSCRIPTEN__
/// The app's portals, kept beside its lenses (portalsFile()).
/// @param application The application.
/// @param screen The app's screen.
/// @param window Its main window.
/// @param opened The app.
/// @param options The command line (its data folder).
/// @param count The portals the process has open.
/// @return Them.
std::unique_ptr<Portals> openPortals(affresco::Application& application, affresco::Screen& screen,
                                     affresco::Window& window, const Opened& opened, const Options& options,
                                     PortalCount& count) {
	auto portals = std::make_unique<Portals>(
	    Portals::Link{.application = application,
		              .screen = screen,
		              .main = window,
		              .count = count,
		              .file = portalsFile(options.dataDir, opened.manifest.id, opened.location), // where its grants are
		              .name = opened.manifest.name});
	return portals;
}

/// With --nrepl, lets nREPL clients connect to the app's program (Screen::listenEditor()), and keeps the port
/// in .nrepl-port in the app's folder while it runs.
/// @param screen The app's screen, with its window.
/// @param app The application, which delivers the server's messages.
/// @param options The command line.
/// @param opened The app.
/// @return The port file, or nullptr without --nrepl.
/// @throws std::runtime_error If the app isn't a program, or the port is taken.
std::unique_ptr<EditorPort> listenForEditors(affresco::Screen& screen, affresco::Application& app,
                                             const Options& options, const Opened& opened) {
	if(!options.editor) return nullptr;
	affresco::net::EditorServerOptions server;
	server.port = options.editorPort;
	const std::uint16_t port = screen.listenEditor(app, std::move(server));
	return std::make_unique<EditorPort>(std::filesystem::absolute(opened.entry).parent_path(), port);
}
#endif

/// Gives the screen what this run grants it: what the person allowed the app, its own socket folder for its
/// channels, the command line's folder, programs and mode, the Launcher's own grants, and usage and the locale.
/// @param screen The screen.
/// @param opened The app.
/// @param options The command line.
/// @param allowed What the person allowed the app.
/// @param screenshotOnly Whether this is a plain screenshot run, which shows the Launcher's stand-ins, asks nothing and
/// stays in the default locale.
/// @param grantOwn The Launcher's own grants, or empty.
/// @throws std::runtime_error If a program of --allow, or one of the Launcher's grants, is refused.
void grantRun(affresco::Screen& screen, const Opened& opened, const Options& options, const Allowed& allowed,
              bool screenshotOnly, const Session::GrantOwn& grantOwn) {
	applyGrants(screen, opened.manifest, allowed, screenshotOnly);
	// Its channels reach its own socket folder, never another app's nor the Launcher's (SECURITY.md, "Channels")
	screen.setSocketDirectory(options.socketDir);
	screen.confineChannels(true);
	if(!options.folder.empty()) screen.services().addRoot("workspace", options.folder);
	for(const std::string& spec : options.allowed)
		if(const auto refused = affresco::services::grantProgram(screen.services(), spec))
			throw std::runtime_error("--allow " + spec + ": " + *refused);
	if(grantOwn && !screenshotOnly) grantOwn(screen); // a screenshot shows the Launcher's stand-ins
	if(options.mode) screen.setModeForThisRun(*options.mode);
	if(options.usage && !screenshotOnly) enableUsage(screen);
	if(screenshotOnly) return; // screenshots stay in the default locale
#ifdef __EMSCRIPTEN__          // whoever opens the page chose no language in the app: it starts in the browser's
	screen.preferLocale(affresco::format::systemLocale());
#else
	screen.setLocale(affresco::format::systemLocale());
#endif
}

#ifndef __EMSCRIPTEN__ // a browser tab has no local sockets to listen on (web/README.md)
/// Lets peers change the screen over this host's two sockets: studio.sock for a reviewing client, agent.sock
/// for an agent.
/// @param screen The screen.
/// @param app The application, which delivers their messages.
/// @param options The command line: the socket folder, made private if missing.
/// @throws std::exception If a socket can't be opened.
void listenForPeers(affresco::Screen& screen, affresco::Application& app, const Options& options) {
	createSocketDir(options.socketDir);
	screen.listen(app, options.socketDir / "studio.sock", "studio");
	screen.listen(app, options.socketDir / "agent.sock", "agent");
	std::cerr << "affrescoui_launcher: listening in " << options.socketDir.string() << " (studio.sock, agent.sock)"
	          << ", mode " << affresco::toString(screen.versions().mode()) << '\n';
}
#endif

} // namespace

bool firstFrameOnly() {
	return environmentHas("AFFRESCOUI_SCREENSHOT") && !environmentHas("AFFRESCOUI_SCREENSHOT_AFTER");
}

Session::Session(affresco::Application& application, const Opened& opened, const Options& options,
                 const Allowed& allowed, const GrantOwn& grantOwn, PortalCount& portalCount)
    : application_(application) {
	// A plain screenshot run shows the file as it is, so it neither loads nor writes the screen's history
	const bool screenshotOnly = firstFrameOnly();
	assistant_ =
	    std::make_unique<affresco::intelligence::HostAssistant>(application, options.dataDir, assetsDirectory());
	using History = affresco::Screen::History;
	affresco::Screen& screen =
	    screen_.emplace(openScreen(opened, options, screenshotOnly ? History::InMemory : History::OnDisk));
	try {
		grantRun(screen, opened, options, allowed, screenshotOnly, grantOwn);
		window_ = &screen.createWindow(application);
		if(!screenshotOnly) startAssistant(*assistant_, screen, options, allowed);
		if(!screenshotOnly) giveSpeech(screen, application, options, allowed);
		if(!screenshotOnly && !options.ask.empty()) ask(options.ask);
#ifndef __EMSCRIPTEN__ // a browser tab has one window
		if(!screenshotOnly)
			changes_ = std::make_unique<ChangesWindow>(
			    application, screen, *window_,
			    hostScreenFile(assetsDirectory() / "shared" / "host", "changes"), options.dataDir);
#endif
		if(!screenshotOnly) openTools(screen, opened, options, portalCount);
		applyPlugins(screen, options.plugins);
		checkScenariosForEvidence(screen, opened.entry);
#ifndef __EMSCRIPTEN__ // a browser tab has no local sockets to listen on (web/README.md)
		if(!screenshotOnly) {
			offerDevices(opened, options);
			listenForPeers(screen, application, options);
			editorPort_ = listenForEditors(screen, application, options, opened);
		}
#endif
	} catch(...) {
		close();
		throw;
	}
}

Session::~Session() { close(); }

void Session::openTools(affresco::Screen& screen, const Opened& opened, const Options& options,
                        [[maybe_unused]] PortalCount& portalCount) {
	lenses_ = openLenses(screen, *window_, opened, options);
	draw_ = std::make_unique<Draw>(screen, *window_);
	forms_ = openForms(screen, *window_, opened, options);
	style_ = std::make_unique<Style>(screen, *window_);
#ifndef __EMSCRIPTEN__        // a browser tab has one window
	if(!options.file.empty()) // an app's, never the Launcher's (P7)
		portals_ = openPortals(application_, screen, *window_, opened, options, portalCount);
#endif
	sculpt_ = std::make_unique<Sculpt>(screen, *window_, portals_.get(),
	                                   [this](const affresco::format::PortalPart& part) { offerPart(part); });
	toolbox_ = std::make_unique<Toolbox>(screen, *window_, lenses_.get(), forms_.get(), style_.get(),
	                                     toolboxFile(options.dataDir, opened.manifest.id, opened.location));
	if(portals_) // reopened at their places once the loop runs, the app built
		application_.post([this, alive = std::weak_ptr<bool>(alive_)] {
			if(!alive.expired() && portals_) portals_->restore();
		});
}

void Session::offerPart([[maybe_unused]] const affresco::format::PortalPart& part) {
#ifndef __EMSCRIPTEN__
	if(!devices_) return;
	devices_->offerPart(part.spec, portalTitle(part.spec), part.panel->screenBounds(), [this, spec = part.spec] {
		if(portals_) portals_->closePart(spec); // it is on the device now, not in a window here
	});
#endif
}

#ifndef __EMSCRIPTEN__
void Session::offerDevices(const Opened& opened, const Options& options) {
	const bool hidden = environmentHas("AFFRESCOUI_HIDDEN");
#ifdef AFFRESCOUI_TEST_DEVICES
	const bool tested = hidden && environmentHas("AFFRESCOUI_DEVICES_TEST"); // its panel opens by itself, on 127.0.0.1
#else
	constexpr bool tested = false;
#endif
	// Not the Launcher's: it opens apps and holds the settings, which stay on this computer
	if(options.file.empty() || (hidden && !tested)) return;
	devices_ = std::make_unique<Devices>(
	    application_, *window_, hostScreenFile(assetsDirectory() / "shared" / "host", "devices"),
	    deviceShareLink(application_, *screen_, deviceSiteOfRun(options.deviceSite), tested), opened.manifest.name);
#ifdef AFFRESCOUI_TEST_DEVICES
	if(!tested) return;
	application_.post([this, alive = std::weak_ptr<bool>(alive_)] {
		if(!alive.expired() && devices_) devices_->openForTest();
	});
#endif
}
#endif

void Session::close() noexcept {
#ifndef __EMSCRIPTEN__
	devices_.reset();    // first: no device comes or writes while the rest goes
	editorPort_.reset(); // the port file first, then the server with the screen
#endif
	toolbox_.reset(); // before the choosers it opens
	sculpt_.reset();  // before the portals it cuts out into
	portals_.reset(); // their portals before the screen, their windows before the main one they share
	style_.reset();
	forms_.reset();
	draw_.reset();
	lenses_.reset();
	changes_.reset();
	screen_.reset();
	assistant_.reset();
	if(window_ != nullptr) application_.destroyWindow(*window_);
	window_ = nullptr;
}

void Session::show() {
	if(portals_) portals_->showMain();
	else window_->focus();
}

void Session::ask(std::string text) {
	application_.post([this, alive = std::weak_ptr<bool>(alive_), text = std::move(text)] {
		if(alive.expired() || !screen_) return;
		screen_->runAction("assistant.start", window_->root(), affresco::json{{"text", text}}.dump());
	});
}

} // namespace host
