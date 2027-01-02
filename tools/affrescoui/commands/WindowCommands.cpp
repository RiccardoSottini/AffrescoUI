/// @file
/// `affrescoui run` and `affrescoui render`: the commands that open a window.

#include "Cli.hpp"
#include "JsonText.hpp"

#include "SocketDir.hpp" // from apps/ui/shared: the socket folder's checks, shared with affrescoui_launcher
#ifndef __EMSCRIPTEN__
#include "EditorPort.hpp" // from apps/ui/shared: the .nrepl-port file, shared with affrescoui_launcher
#endif

#include <affresco/affresco.hpp>
#include <affresco/automation/Scenarios.hpp> // unconnectedScreen()
#include <affresco/core/Portable.hpp>        // environmentVariable()
#include <affresco/net/SignIn.hpp>
#include <affresco/net/Url.hpp>
#include <affresco/notation/Notation.hpp>

#include "Png.hpp" // the library's PNG encoder (modules/ui/screen/src)

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <iostream>
#include <memory>
#include <optional>

namespace affresco::cli {

namespace {

/// The widest and tallest frame `render` draws, in pixels: the renderbuffer size every desktop OpenGL driver
/// offers (Apple's and Mesa's llvmpipe have 16,384). A larger one came back black, after allocating gigabytes for it.
constexpr int maxFrameSide = 16384;

/// Reads a whole number from the command line.
/// @param text The digits.
/// @param option The option, for the error.
/// @return The number.
/// @throws UsageError If it isn't one from 1 to 100000.
int wholeNumber(std::string_view text, std::string_view option) {
	int value = 0;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
	if(error != std::errc() || end != text.data() + text.size() || value < 1 || value > 100000)
		throw UsageError(std::string(option) + ": expected a whole number, got '" + std::string(text) + "'");
	return value;
}

/// Reads a display scale from the command line: a whole number of quarters from 1 to ScreenImages::maxScale
/// (1, 1.25, 1.5, 1.75, 2), the scales displays are set to; text is rasterised at a quarter, so it matches exactly.
/// @param text The number, e.g. "1.25".
/// @return The scale.
/// @throws UsageError If it isn't one of them; the message lists them.
float quarterScale(std::string_view text) {
	constexpr int mostQuarters = ScreenImages::maxScale * 4;
	std::string accepted = "1";
	for(int quarters = 5; quarters <= mostQuarters; ++quarters)
		accepted += std::format("{}{}", quarters == mostQuarters ? " or " : ", ", quarters / 4.0);
	const std::string digits(text);
	char* end = nullptr;
	const double scale = digits.empty() ? 0.0 : std::strtod(digits.c_str(), &end); // the "C" locale: a dot
	const double quarters = scale * 4.0;
	if(end != digits.c_str() + digits.size() || !std::isfinite(scale) || scale < 1.0 ||
	   scale > ScreenImages::maxScale || quarters != std::floor(quarters))
		throw UsageError("--scale: expected " + accepted + ", got '" + digits + "'");
	return static_cast<float>(scale);
}

/// Reads a mode.
/// @param text "default", "acceptEdits" or "plan".
/// @return The mode.
/// @throws UsageError If it is none of them.
Mode modeOf(const std::string& text) {
	const std::optional<Mode> mode = modeFromString(text);
	if(!mode) throw UsageError("--mode: expected default, acceptEdits or plan");
	return *mode;
}

/// Applies change sets the screen's history doesn't have yet, like affrescoui_launcher --plugin.
/// @param screen The screen.
/// @param plugins The change set files.
/// @throws std::runtime_error If one can't be read or applied.
void applyPlugins(Screen& screen, const std::vector<std::string>& plugins) {
	for(const std::string& plugin : plugins) {
		const std::string text = readFile(plugin);
		if(screen.hasImported(text)) continue;
		if(std::string error; !screen.importChanges(text, &error))
			throw std::runtime_error(std::format("{}: {}", plugin, error));
		std::cerr << "plugin applied: " << plugin << " (revision " << screen.revision() << ")\n";
	}
}

/// What `run` is told.
struct RunOptions {
	std::filesystem::path file;                                               ///< The screen.
	std::filesystem::path socketDirectory = Screen::defaultSocketDirectory(); ///< Where peers connect.
	std::filesystem::path data = Screen::defaultDataDirectory();              ///< The history and "persist" state.
	std::optional<Mode> mode;                                                 ///< For this run only, if given.
	std::vector<std::string> plugins;                                         ///< Change sets to apply once.
	std::string client;           ///< Which client of an app that has several (--client), or "".
	std::string server;           ///< Another address for its server (--server), or "" for its own.
	bool print = false;           ///< Print a Lisp file's built tree instead of showing it.
	bool editor = false;          ///< Let nREPL clients connect (--nrepl), each once the person says yes.
	std::uint16_t editorPort = 0; ///< Their port on 127.0.0.1 (--nrepl PORT); 0 for any free one.
};

/// Reads the port that may follow --nrepl.
/// @param text The argument after it.
/// @return The port, or nothing if the argument isn't one (then it is read as itself).
std::optional<std::uint16_t> portOf(std::string_view text) {
	unsigned port = 0;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), port);
	if(text.empty() || error != std::errc() || end != text.data() + text.size() || port > 65535U) return std::nullopt;
	return static_cast<std::uint16_t>(port);
}

/// Takes an option of `run` that has a value.
/// @param options Receives it. @param arg The option. @param value What follows it.
/// @throws UsageError If there is no such option.
void giveOption(RunOptions& options, std::string_view arg, std::string_view value) {
	if(arg == "--socket") options.socketDirectory = value;
	else if(arg == "--data") options.data = value;
	else if(arg == "--mode") options.mode = modeOf(std::string(value));
	else if(arg == "--client") options.client = value;
	else if(arg == "--server") options.server = value;
	else if(arg == "--plugin") options.plugins.emplace_back(value);
	else throw UsageError("unknown option " + std::string(arg));
}

/// Reads `run`'s command line. Options repeat (--plugin), so Arguments doesn't read it.
/// @param args The arguments.
/// @return The options.
/// @throws UsageError If they are wrong.
RunOptions runOptions(std::span<const std::string_view> args) {
	RunOptions options;
	for(std::size_t i = 0; i < args.size(); ++i) {
		const std::string_view arg = args[i];
		if(!arg.starts_with('-')) {
			if(!options.file.empty()) throw UsageError("unexpected " + std::string(arg));
			options.file = arg;
			continue;
		}
		if(arg == "--print") {
			options.print = true;
			continue;
		}
		if(arg == "--nrepl") {
			options.editor = true;
			if(const std::optional<std::uint16_t> port = i + 1 < args.size() ? portOf(args[i + 1]) : std::nullopt) {
				options.editorPort = *port;
				++i;
			}
			continue;
		}
		if(i + 1 >= args.size()) throw UsageError(std::string(arg) + " needs a value, or isn't an option of run");
		giveOption(options, arg, args[++i]);
	}
	if(options.file.empty()) throw UsageError("expected one screen file");
	return options;
}

/// The app a file opens as: an app's folder, its app.lisp, or the entry screen its manifest names,
/// in either notation (a program's entry names its other files with an `include` form only an app's loader reads).
/// @param file The file, or a folder.
/// @return The app's folder, or nothing for a screen of its own.
/// @throws ScreenError If the manifest beside it can't be read.
std::optional<std::filesystem::path> appLocation(const std::filesystem::path& file) {
	std::error_code error;
	if(std::filesystem::is_directory(file, error)) return file;
	if(notation::isNamedDocument(file, "app")) return file.parent_path();
	if(!Screen::appOf(file).empty()) return file.parent_path();
	return std::nullopt;
}

#ifndef __EMSCRIPTEN__
/// With --nrepl, lets nREPL clients connect to the app's program (Screen::listenEditor()), and keeps the port
/// in .nrepl-port in the app's folder while it runs; a plain screenshot (AFFRESCOUI_SCREENSHOT alone) takes none.
/// @param screen The screen, with its window.
/// @param app The application, which delivers the server's messages.
/// @param options The command line.
/// @param folder The app's folder, or the screen file's.
/// @return The port file, or nullptr when there is no server.
/// @throws std::runtime_error If the screen isn't a program, or the port is taken.
std::unique_ptr<EditorPort> listenForEditors(Screen& screen, Application& app, const RunOptions& options,
                                             const std::filesystem::path& folder) {
	if(!options.editor ||
	   (environmentVariable("AFFRESCOUI_SCREENSHOT") && !environmentVariable("AFFRESCOUI_SCREENSHOT_AFTER")))
		return nullptr;
	net::EditorServerOptions server;
	server.port = options.editorPort;
	const std::uint16_t port = screen.listenEditor(app, std::move(server));
	return std::make_unique<EditorPort>(std::filesystem::absolute(folder), port);
}
#endif

/// Lets a client of a server (RFC 0009) reach it: a server on this machine, or the one --server names. Any other asks
/// the person first, which the Launcher does. Its session is kept with the system's secrets.
/// @param screen The screen, before its window is made.
/// @param place The app's folder, or the screen's file.
/// @param server --server, or "".
/// @throws UsageError If --server isn't an address.
void reachServers(Screen& screen, const std::filesystem::path& place, const std::string& server) {
	const json connections = json::parse(screen.documentJson()).value("connections", json::object());
	const bool client = std::ranges::any_of(connections, [](const json& one) { return one.contains("server"); });
	if(!client) {
		if(!server.empty()) throw UsageError("--server: this app has no server");
		return;
	}
	if(!environmentVariable("AFFRESCOUI_HIDDEN")) { // a check leaves nothing in the person's keychain
		net::SignInOptions kept;
		kept.store = net::systemSecretStore("AffrescoUI");
		const format::AppManifest* const app = screen.app(); // two clients are two sign-ins
		kept.application = net::applicationAt(app ? app->id : "", place);
		screen.setSignInOptions(std::move(kept));
	}
	if(!server.empty()) {
		if(const std::optional<std::string> error = screen.network().allow(server))
			throw UsageError("--server: " + *error);
		screen.setServerAddress(server);
		return;
	}
	for(const json& one : connections) {
		const std::optional<net::Url> url = net::parseUrl(one.value("server", std::string()));
		if(url && net::isLoopback(url->host)) static_cast<void>(screen.network().allow(url->origin()));
		else if(url)
			std::cerr << "affrescoui run: " << url->origin() << " isn't this machine: --server " << url->origin()
			          << " lets the app reach it\n";
	}
}

/// `run`: shows a screen and lets peers change it, like affrescoui_launcher.
/// @param args The arguments.
/// @return How it ended.
Exit runScreen(std::span<const std::string_view> args) {
	const RunOptions options = runOptions(args);
	std::optional<std::filesystem::path> location = appLocation(options.file);
	if(location) location = Screen::clientOf(*location, options.client);
	if(location && options.print) { // the app's document, as the host loads it: its program built, its files merged
		const Screen loaded = Screen::fromApp(*location, {}, Screen::History::InMemory);
		std::cout << printText(parseText(loaded.documentJson())) << std::flush;
		return Exit::Success;
	}
	if(!location)
		if(const std::optional<Exit> built = runLisp(options.file, options.print)) return *built;
	Application app;
	Screen screen = location ? Screen::fromApp(*location, options.data) : Screen::fromFile(options.file, options.data);
	registerApplicationTypes(screen);
	if(options.mode) screen.setModeForThisRun(*options.mode);
	reachServers(screen, location.value_or(options.file), options.server);
	screen.setSocketDirectory(options.socketDirectory); // its channels reach this program's sockets only
	screen.confineChannels(true);
	screen.createWindow(app);
	applyPlugins(screen, options.plugins);
	createSocketDir(options.socketDirectory);
	screen.listen(app, options.socketDirectory / "studio.sock", "studio");
	screen.listen(app, options.socketDirectory / "agent.sock", "agent");
	std::cerr << "affrescoui run: listening in " << options.socketDirectory.string()
	          << " (studio.sock, agent.sock), mode " << toString(screen.versions().mode()) << '\n';
#ifndef __EMSCRIPTEN__
	// Goes before the screen: the file first, then the server with it
	const std::unique_ptr<EditorPort> editorPort =
	    listenForEditors(screen, app, options, location ? *location : options.file.parent_path());
#endif
	return app.run() == 0 ? Exit::Success : Exit::Failure;
}

} // namespace

Command runCommand() {
	return {
	    "run",
	    "<file> [--print] [--socket DIR] [--data DIR] [--mode default|acceptEdits|plan] [--plugin changes.json]... "
	    "[--nrepl [PORT]] [--client NAME] [--server ADDRESS]",
	    "Show a screen or an app (its folder, its manifest or its entry) and let peers change it, like "
	    "affrescoui_launcher; a Lisp program of its own, or --print, prints the tree it builds; --nrepl lets an "
	    "nREPL client evaluate into an app written as a program, on 127.0.0.1, once the person says yes in the app; "
	    "--client chooses among the clients of an app with a server, and --server is where that server is",
	    runScreen};
}

namespace {

/// `render`: a picture of a screen's first frame, drawn offscreen.
/// @param args The arguments.
/// @return How it ended.
// Drawn as the rendering check draws a first frame: a hidden window, offscreen at the scale asked for, the file as it
// is (no history, no saved state), channels finding nobody
Exit renderScreen(std::span<const std::string_view> args) {
	if(std::ranges::contains(args, std::string_view("--html"))) return renderPage(args);
	static constexpr std::array<std::string_view, 3> valued = {"-o", "--scale", "--size"};
	const Arguments arguments(args, valued, {});
	const std::filesystem::path file = arguments.file();
	const std::optional<std::string> out = arguments.value("-o");
	if(!out) throw UsageError("expected -o out.png");
	const float scale = quarterScale(arguments.value("--scale").value_or("1"));

	Application app(ApplicationOptions{nullptr, true}); // never on screen
	const std::filesystem::path frame = std::filesystem::path(*out).concat(".ppm");
	// An app's folder is drawn as its app, its relative paths found in it
	const std::filesystem::path folder = appLocation(file).value_or(file.parent_path());
	Screen screen = automation::unconnectedScreen(automation::screenDocument(file), folder,
	                                              frame.parent_path() / "affrescoui-render-no-host");
	registerApplicationTypes(screen);
	Window& window = screen.createWindow(app);
	if(const std::optional<std::string> size = arguments.value("--size")) {
		const std::size_t x = size->find('x');
		if(x == std::string::npos) throw UsageError("--size: expected WIDTHxHEIGHT, e.g. 1280x800");
		window.setSize(wholeNumber(std::string_view(*size).substr(0, x), "--size"),
		               wholeNumber(std::string_view(*size).substr(x + 1), "--size"));
		// A frame at the new size first: a form that only it shows asks for its images then, so they're waited for
		window.render();
	}
	// The window's size comes from --size or the file. In double, so a huge one can't overflow, rounded as the
	// picture's sides are
	if(std::round(std::max(window.width(), window.height()) * static_cast<double>(scale)) > maxFrameSide)
		throw std::runtime_error(std::format("a frame of {}x{} at scale {} is larger than {} pixels a side",
		                                     window.width(), window.height(), scale, maxFrameSide));

	screen.waitForImages(); // image files decode on a worker thread
	if(!window.saveScreenshot(frame, scale)) throw std::runtime_error("couldn't draw the frame");
	const std::optional<detail::RgbImage> image = detail::readPpm(frame);
	std::filesystem::remove(frame);
	if(!image) throw std::runtime_error("couldn't read the frame back");
	writeFile(*out, detail::encodePng(image->width, image->height, image->rgb));
	std::cout << *out << ": " << image->width << 'x' << image->height << " pixels\n";
	return Exit::Success;
}

} // namespace

Command renderCommand() {
	return {"render",
	        "<file> -o out.png [--scale 1|1.25|1.5|1.75|2] [--size WIDTHxHEIGHT] | --html <file> -o page.html [--size "
	        "WIDTHxHEIGHT]",
	        "Draw a screen's first frame offscreen, to a PNG; --html writes it as one web page, its text readable and "
	        "searchable, with no script",
	        renderScreen};
}

} // namespace affresco::cli
