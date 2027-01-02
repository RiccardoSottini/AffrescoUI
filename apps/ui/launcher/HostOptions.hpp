#pragma once

/// @file
/// affrescoui_launcher's command line (host.cpp): the options it takes, read from the arguments, and the
/// environment that completes them.

#include <affresco/Screen.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

namespace host {

/// What the command line asks for.
struct Options {
	std::string file; ///< The screen file; "" for the Launcher.
	std::string client; ///< Which client of an app that has several (--client), or "" for the first.
	std::filesystem::path socketDir = affresco::Screen::defaultSocketDirectory(); ///< Where peers connect.
	std::filesystem::path dataDir = affresco::Screen::defaultDataDirectory();     ///< Where the history is kept.
	/// For this run only: without --mode, the one a reviewer last chose, which the screen's history keeps.
	std::optional<affresco::Mode> mode;
	std::vector<std::string> plugins;    ///< The change sets to apply, in order.
	bool usage = false;                  ///< Count usage summaries, with the person's consent (off by default).
	std::filesystem::path folder;        ///< The folder "workspace", or empty until the person chooses one.
	std::vector<std::string> allowed;    ///< The programs granted (Grants.hpp's specs).
	std::string ask;                     ///< The person's first request to the assistant, or "".
	std::filesystem::path apps;          ///< The Launcher's apps folder; empty for AffrescoUI in the home folder.
	std::vector<std::string> grants;     ///< Capabilities allowed for this run, by key (--grant).
	std::string forget;                  ///< The app whose decisions to forget (--permissions), or "".
	bool editor = false;                 ///< Let nREPL clients connect (--nrepl), each once the person says yes.
	std::uint16_t editorPort = 0;        ///< Their port on 127.0.0.1 (--nrepl PORT); 0 for any free one.
	std::filesystem::path catalogue;     ///< The Launcher's catalogue (--catalogue DIR); empty for the one shipped.
	std::filesystem::path deviceSite;    ///< The browser build a phone is given (--device-site DIR, Devices.hpp).
	std::string join;                    ///< The link to another computer's app (--join), or ""; never logged.
	bool trustUnsignedCatalogue = false; ///< Read --catalogue DIR's index unsigned: development only, with a warning.
};

/// Reads the command line.
/// @param argc The number of arguments, the program's name included.
/// @param argv The arguments.
/// @param errors Where the usage goes when an argument isn't known (std::cerr).
/// @return The options, or std::nullopt after printing the usage if an argument isn't known, or --join comes with an
/// app (or --permissions), as the app is the other computer's.
[[nodiscard]] std::optional<Options> parseArguments(int argc, const char* const* argv, std::ostream& errors);

/// Whether an environment variable is set (getenv_s on Windows, where getenv is deprecated).
/// @param name The variable.
/// @return true if it is.
[[nodiscard]] bool environmentHas(const char* name);

/// The Launcher's apps folder: --apps DIR, else "AffrescoUI" in the home folder, where a person sees it.
/// @param options The command line.
/// @return It, absolute; empty if there is no home folder.
[[nodiscard]] std::filesystem::path appsFolder(const Options& options);

} // namespace host
