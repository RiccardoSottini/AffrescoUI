/// @file
/// affrescoui_server: serves documents, or an app over the web, headless (apps/server/README.md).
///
///   affrescoui_server --folder DIR [--listen 127.0.0.1:7420] [--allow-remote] [--origin URL]...
///                     [--introspect URL --client FILE --people FILE | --userinfo URL --people FILE]
///   affrescoui_server --folder DIR --app APP [--public] [--url https://HOST] [--network ORIGIN]...
///                     [--listen 127.0.0.1:7420] [--allow-remote] [--documents ADDRESS:PORT]
///                     [--engine SITE]
///   affrescoui_server --folder DIR --add-token NAME

#include "AppServer.hpp"
#include "MainLoop.hpp"

#include <affresco/documents/DocumentServer.hpp>
#include <affresco/documents/TokenFile.hpp>
#include <affresco/documents/UserInfoVerifier.hpp>
#include <affresco/render/Application.hpp>
#include <affresco/themes/Themes.hpp>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <exception>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <pthread.h>
#endif

namespace {

constexpr std::chrono::seconds drainTime{5}; ///< How long the requests under way have to end as it stops.

/// The command line.
struct Options {
	std::filesystem::path folder;            ///< --folder.
	std::string listen = "127.0.0.1:7420";   ///< --listen.
	std::string addToken;                    ///< --add-token.
	std::string userinfo;                    ///< --userinfo: OAuth access tokens are checked there.
	std::string introspect;                  ///< --introspect: OAuth access tokens are introspected there.
	std::filesystem::path client;            ///< --client: the server's client id and secret, for --introspect.
	std::filesystem::path people;            ///< --people: who, by OAuth subject, may connect.
	affresco::net::PeerServerOptions server; ///< --allow-remote, --origin.
	affresco::pages::ServedApp app;          ///< --app, --network.
	std::string url;                         ///< --url: the address people open the app at, through a proxy.
	std::string documents;                   ///< --documents: where the documents are served, beside an app.
	std::filesystem::path engine;            ///< --engine: the browser build's site, to take the app's pages over.
	bool openToAll = false;                  ///< --public.
};

/// Sets the option a flag that takes a value names.
/// @param options The options.
/// @param flag The flag, as "--folder".
/// @param value Its value.
/// @return Whether the flag is one that takes a value.
bool setValue(Options& options, const std::string& flag, const std::string& value) {
	if(flag == "--folder") options.folder = value;
	else if(flag == "--listen") options.listen = value;
	else if(flag == "--add-token") options.addToken = value;
	else if(flag == "--userinfo") options.userinfo = value;
	else if(flag == "--introspect") options.introspect = value;
	else if(flag == "--client") options.client = value;
	else if(flag == "--people") options.people = value;
	else if(flag == "--app") options.app.folder = value;
	else if(flag == "--network") options.app.network.push_back(value);
	else if(flag == "--url") options.url = value;
	else if(flag == "--engine") options.engine = value;
	else if(flag == "--documents") options.documents = value;
	else if(flag == "--origin") options.server.allowedOrigins.push_back(value);
	else return false;
	return true;
}

/// Whether the options about an app come with one.
/// @param options The options.
/// @return true if so, or if there are none.
bool hasAppFor(const Options& options) {
	return !options.app.folder.empty() || (options.app.network.empty() && options.url.empty() &&
	                                       options.documents.empty() && options.engine.empty() && !options.openToAll);
}

/// Reads the command line.
/// @param arguments The arguments, without the program's name.
/// @return The options, or std::nullopt after printing the usage.
std::optional<Options> parse(const std::vector<std::string>& arguments) {
	Options options;
	for(std::size_t i = 0; i < arguments.size(); ++i) {
		if(i + 1 < arguments.size() && setValue(options, arguments[i], arguments[i + 1])) ++i;
		else if(arguments[i] == "--allow-remote") options.server.allowRemote = true;
		else if(arguments[i] == "--public") options.openToAll = true;
		else {
			options.folder.clear(); // an unknown flag, or one without its value: print the usage
			break;
		}
	}
	const int providers = int(!options.userinfo.empty()) + int(!options.introspect.empty());
	if(!options.folder.empty() && providers <= 1 && (providers == 1) != options.people.empty() &&
	   options.introspect.empty() == options.client.empty() && hasAppFor(options))
		return options;
	std::cerr
	    << "usage: affrescoui_server --folder DIR [--listen 127.0.0.1:7420] [--allow-remote] [--origin URL]...\n"
	       "                         [--introspect URL --client FILE --people FILE | --userinfo URL --people FILE]\n"
	       "       affrescoui_server --folder DIR --app APP [--public] [--url https://HOST] [--network ORIGIN]...\n"
	       "                         [--listen 127.0.0.1:7420] [--allow-remote] [--documents ADDRESS:PORT]\n"
	       "                         [--engine SITE]\n"
	       "       affrescoui_server --folder DIR --add-token NAME\n";
	return std::nullopt;
}

/// Who checks the tokens: the token file, a provider, or both.
struct Verifiers {
	std::shared_ptr<affresco::documents::TokenFile> tokens{};          ///< The token file; null if there is none.
	std::shared_ptr<affresco::documents::UserInfoVerifier> userinfo{}; ///< The provider; null if there is none.
};

/// Makes the verifiers the options ask for: the token file (always, unless people sign in with a provider and
/// there is none), and the provider's, through introspection or userinfo.
/// @param options The options.
/// @return Them.
/// @throws std::runtime_error If a file they need can't be read.
Verifiers makeVerifiers(const Options& options) {
	using namespace affresco::documents;
	const std::filesystem::path tokenPath = options.folder / "tokens";
	const bool signsIn = !options.userinfo.empty() || !options.introspect.empty();
	const auto tokens =
	    !signsIn || std::filesystem::exists(tokenPath) ? std::make_shared<TokenFile>(tokenPath) : nullptr;
	if(!options.userinfo.empty())
		std::cerr << "affrescoui_server: --userinfo admits a token any app of that provider got for a person in the "
		             "people file; --introspect with the server's own client admits only tokens issued to it\n";
	const auto userinfo =
	    !options.introspect.empty()
	        ? std::make_shared<UserInfoVerifier>(options.introspect, options.people, affresco::net::ClientOptions{},
	                                             readIntrospectionClient(options.client))
	    : signsIn ? std::make_shared<UserInfoVerifier>(options.userinfo, options.people)
	              : nullptr;
	return {tokens, userinfo};
}

/// Stops a loop on SIGINT or SIGTERM (POSIX; the main thread has them blocked, so they come to sigwait).
/// @param loop The loop.
/// @return The thread waiting for them, to keep while the loop runs; none on Windows, where the process is ended.
std::jthread waitForSignals(affresco::server::MainLoop& loop) {
#ifndef _WIN32
	sigset_t signals;
	sigemptyset(&signals);
	sigaddset(&signals, SIGINT);
	sigaddset(&signals, SIGTERM);
	return std::jthread([&loop, signals] {
		int received = 0;
		sigwait(&signals, &received);
		loop.post([&loop] { loop.stop(); });
	});
#else
	static_cast<void>(loop);
	return {};
#endif
}

/// The people who may connect, by name, whichever way they show who they are.
/// @param made The verifiers.
/// @return Their names.
std::vector<std::string> peopleOf(const Verifiers& made) {
	std::vector<std::string> names = made.tokens ? made.tokens->people() : std::vector<std::string>();
	for(const std::string& name : made.userinfo ? made.userinfo->people() : std::vector<std::string>())
		if(std::ranges::find(names, name) == names.end()) names.push_back(name);
	return names;
}

/// Serves the app until the loop is stopped.
/// @param options The options.
/// @param verifier Says whose a token is; null if there are none.
/// @param loop The main loop.
void serveApp(const Options& options, std::shared_ptr<affresco::net::TokenVerifier> verifier,
              affresco::server::MainLoop& loop) {
	affresco::Application application({.morph = affresco::MorphMode::Off, .drawn = false});
	affresco::server::AppServer server(
	    loop, application,
	    {.app = options.app,
		 .data = options.folder,
		 .address = {.listen = options.listen, .allowRemote = options.server.allowRemote, .url = options.url},
		 .openToAll = options.openToAll,
		 .engine = options.engine,
		 .people = std::move(verifier)});
	std::cout << "serving " << options.app.folder.string() << " at " << server.url()
	          << (server.handsOver() ? ", with the engine" : "") << '\n'
	          << std::flush;
	while(loop.turn(server.wait())) server.turn();
	if(!server.drain(drainTime)) std::cerr << "affrescoui_server: some requests were cut\n";
}

/// Serves until SIGINT or SIGTERM (POSIX), or until the process is ended (Windows).
/// @param options The options.
/// @return The exit status.
int serve(const Options& options) {
	using namespace affresco::documents;
	affresco::server::MainLoop loop;
	const bool hasApp = !options.app.folder.empty();
	// An app that is open to everybody needs nobody to sign in
	const bool nobody = hasApp && options.documents.empty() && options.people.empty() &&
	                    !std::filesystem::exists(options.folder / "tokens");
	const Verifiers made = nobody ? Verifiers{} : makeVerifiers(options);
	std::vector<std::shared_ptr<affresco::net::TokenVerifier>> verifiers;
	if(made.tokens) verifiers.push_back(made.tokens);
	if(made.userinfo) verifiers.push_back(made.userinfo);
	const auto verifier = nobody ? nullptr : std::make_shared<ChainVerifier>(std::move(verifiers));
	std::optional<DocumentServer> documents;
	if(!hasApp || !options.documents.empty()) {
		const DocumentServer& served = documents.emplace(
		    loop, options.folder, verifier, [made] { return peopleOf(made); },
		    hasApp ? options.documents : options.listen, options.server);
		std::cout << "serving " << served.documents().size() << " documents on port " << served.port() << '\n'
		          << std::flush; // flushed: whoever started the server may wait for this line
	}
	const std::jthread waiter = waitForSignals(loop);
	if(hasApp) serveApp(options, verifier, loop);
	else
		while(loop.turn(std::nullopt)) {
		}
	return 0;
}

} // namespace

/// Serves the documents or an app, or adds a token.
/// @param argc The argument count.
/// @param argv The arguments.
/// @return The exit status.
int main(int argc, char** argv) {
	affresco::themes::install(); // the kits' components and tokens, which the revisions it accepts are checked with
#ifndef _WIN32
	sigset_t signals; // blocked in every thread, so sigwait() receives them
	sigemptyset(&signals);
	sigaddset(&signals, SIGINT);
	sigaddset(&signals, SIGTERM);
	pthread_sigmask(SIG_BLOCK, &signals, nullptr);
#endif
	try {
		const auto options = parse(std::vector<std::string>(argv + 1, argv + argc));
		if(!options) return 2;
		if(!options->addToken.empty()) {
			std::filesystem::create_directories(options->folder);
			const std::string token = affresco::documents::TokenFile::add(options->folder / "tokens", options->addToken);
			std::cout << token << '\n'; // shown once: only its hash is kept
			return 0;
		}
		return serve(*options);
	} catch(const std::exception& error) {
		std::cerr << "affrescoui_server: " << error.what() << '\n';
		return 1;
	}
}
