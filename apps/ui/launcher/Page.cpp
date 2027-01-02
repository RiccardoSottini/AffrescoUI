/// @file
/// The launcher's end of web/site.js.

#include "Page.hpp"
#include "HostWords.hpp"

#include <affresco/format/Locale.hpp>
#include <affresco/net/Client.hpp>

#include <emscripten.h>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <utility>

// clang-format off

/// Tells the page how its app is, if the page listens.
/// @param state "open", "failed" or "closed".
/// @param detail What more to say; may be empty.
EM_JS(void, affresco_page_show, (const char* state, const char* detail), {
	const site = Module["site"];
	if (site) site["show"](UTF8ToString(state), UTF8ToString(detail));
});

/// Goes to an app of the site.
/// @param app Its name, one the page knows.
/// @param tab Whether in a new tab.
/// @return 1, or 0 if the page has no such app.
EM_JS(int, affresco_page_open, (const char* app, int tab), {
	const site = Module["site"];
	return site && site["open"](UTF8ToString(app), tab !== 0) ? 1 : 0;
});

/// The runtime functions the code above calls, which the linker must keep.
EM_JS_DEPS(affresco_page, "$UTF8ToString");

// clang-format on

namespace host {

namespace {

using affresco::json;

/// The question's title, after the app's name.
constexpr Words mayConnect{.en = " wants to connect to a server",
                           .es = " quiere conectarse a un servidor",
                           .fr = " veut se connecter à un serveur"};
constexpr Words allow{.en = "Allow", .es = "Permitir", .fr = "Autoriser"};                   ///< Its assent.
constexpr Words decline{.en = "Don't allow", .es = "No permitir", .fr = "Ne pas autoriser"}; ///< Its refusal.

/// The longest name of an app shown, in bytes.
constexpr std::size_t longestName = 80;
/// The longest reason of an app shown, in bytes.
constexpr std::size_t longestWhy = 300;

/// What an app's servers are asked with, kept by the screen's network for as long as it may refuse one.
struct Asking {
	FirstUse first;               ///< What there is to ask.
	Decisions decisions;          ///< What the person decided.
	std::string name;             ///< The app's name.
	std::filesystem::path grants; ///< Where the decisions are kept.
};

/// Takes the person's answer about a server.
/// @param asking The app's questions.
/// @param network The app's network.
/// @param server The server asked about.
/// @param yes The answer.
void answer(Asking& asking, affresco::net::Client& network, const affresco::format::AppCapability& server, bool yes) {
	asking.first.answered();
	if(!yes) return;
	static_cast<void>(network.allow(server.name));
	asking.decisions[server.key()] = true;
	try {
		saveDecisions(asking.grants, asking.decisions);
	} catch(const std::exception& error) { // it is allowed all the same, for this visit
		std::cerr << "affrescoui_launcher: " << error.what() << '\n';
	}
}

} // namespace

void pageOpened() { affresco_page_show("open", ""); }

void pageFailed(const std::string& why) { affresco_page_show("failed", why.c_str()); }

void pageClosed() { affresco_page_show("closed", ""); }

void givePageOpen(affresco::Screen& screen) {
	screen.onCall("page.open", [&screen](const std::string& argumentsJson) {
		if(!screen.personPressing()) throw std::runtime_error("only the person's own click or key opens an app");
		const json arguments = json::parse(argumentsJson, nullptr, false);
		if(!arguments.is_object()) throw std::runtime_error("page.open needs the app to open");
		std::string app = arguments.value("app", std::string());
		if(arguments.value("notation", std::string("lisp")) == "json") app += "-json"; // its page beside the Lisp one
		if(affresco_page_open(app.c_str(), arguments.value("tab", false) ? 1 : 0) == 0)
			throw std::runtime_error("this site has no app " + plainText(app, longestName));
		return std::string("null");
	});
}

void askOnFirstUse(affresco::Screen& screen, affresco::Window& window, const affresco::format::AppManifest& app,
                   const std::filesystem::path& grants) {
	Decisions decisions = loadDecisions(grants);
	FirstUse first(app, decisions);
	if(first.empty()) return;
	const auto asking = std::make_shared<Asking>(std::move(first), std::move(decisions), app.name, grants);
	affresco::net::Client& network = screen.network();
	network.onRefused([asking, &network, &window](const std::string& url) {
		const auto server = asking->first.wanted(url);
		if(!server) return;
		const std::string locale = affresco::format::systemLocale();
		const std::uint64_t question =
		    window.confirm({.title = plainText(asking->name, longestName) + std::string(mayConnect.in(locale)),
			                .message = plainText(server->why, longestWhy),
			                .text = server->name,
			                .accept = std::string(allow.in(locale)),
			                .decline = std::string(decline.in(locale))},
			               [asking, &network, server = *server](bool yes) { answer(*asking, network, server, yes); });
		if(question == 0) asking->first.postponed();
	});
}

} // namespace host
