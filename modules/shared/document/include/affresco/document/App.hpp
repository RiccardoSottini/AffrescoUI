#pragma once

/// @file
/// Apps (SCREEN_FORMAT.md, "Apps: app.lisp"): an app is a folder of files that a stock host runs, described by
/// its `app.lisp`: its name and icon, the screen it opens, its own kits and themes, the capabilities it asks the person
/// for, its data models and seed data, and its assets. The manifest is untrusted input: parseApp() checks it whole.

#include "affresco/core/Json.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format {

/// The longest app.lisp read, in bytes.
inline constexpr std::size_t maxAppManifestBytes = std::size_t{256} * 1024;

/// One thing an app asks the person to allow.
struct AppCapability {
	/// What it reaches.
	enum class Kind {
		Network,    ///< Servers at an origin ("https://api.example.com"): the screen's `connections`.
		Folder,     ///< A folder of the person's, by the root name the screen's `services` use ("workspace").
		Program,    ///< A program the screen's `process` services run: a name on the PATH, "shell" or "git".
		Audio,      ///< Sound on the system's output: the screen's `audio`.
		Microphone, ///< The microphone, from the person's own press, for its `listen` steps.
		Assistant,  ///< The host's own agent, which answers its `ask` steps with the provider the person set up.
		Files,      ///< The open and save dialogs: `saveFile`, `openFile`, `export` and an image's open and save.
		Windows,    ///< The screen's other windows: its `windows` section, opened by `openWindow`.
		Channels    ///< The screen's `channels`: programs it talks to, in its own host's socket folder, or peers.
	};
	Kind kind = Kind::Network; ///< What.
	std::string name;          ///< The origin, root or program; for a kind with no names, the kind ("audio").
	std::string why;           ///< What the app does with it, shown to the person when it asks.
	bool write = false;        ///< For a folder: written, not only read.

	/// The name the person's decision is remembered by: "network:https://api.example.com", "folder:workspace",
	/// "program:git", "audio", "microphone", "assistant", "files", "windows" or "channels". A folder written is another
	/// capability than the same folder read.
	/// @return The key.
	[[nodiscard]] std::string key() const;

	/// Whether it is a program that runs whatever command it is given: a shell or an interpreter ("shell",
	/// "sh", "bash", "python3.12", "node.exe", ...), which lets the app do anything the person may.
	/// @return Whether it is.
	[[nodiscard]] bool runsAnyCommand() const;
};

/// How an app is opened by its address in a browser (SCREEN_FORMAT.md, "Apps: app.lisp", `web`): read by a server that
/// serves it. The host and the desktop ignore it.
struct AppWeb {
	/// Which of the three stages of a served page the app has.
	enum class Render : std::uint8_t {
		Auto,   ///< The first page, live from the server, then live in the browser once the engine has loaded.
		Static, ///< The first page only, the same for everyone.
		Server, ///< The first page, then live from the server: nothing of the engine is downloaded.
		Client, ///< The first page, then live in the browser.
	};
	Render render = Render::Auto; ///< Which stages.
	bool openToAll = false;       ///< `public`: whether someone who hasn't signed in may open it.

	/// Equal when both are.
	bool operator==(const AppWeb&) const = default;
};

/// A client of an app that has a server (RFC 0009): one of "clients".
struct AppClient {
	std::string name;               ///< Its name ("guest").
	std::string entry;              ///< Its screen, a file in the app's folder; "" for one made from the contract.
	std::vector<std::string> roles; ///< The roles it is for.
	std::string note;               ///< One line about it, or "".
};

/// An app's manifest, as parseApp() read it.
struct AppManifest {
	std::string id;                                        ///< Its id: [a-z0-9-], at most 64; its data is kept by it.
	std::string name;                                      ///< Its name, shown by the host.
	std::string description;                               ///< One line about it, or "".
	std::string icon;                                      ///< Its icon, a file in its folder, or "".
	std::string release;                                   ///< Its release, three numbers ("1.2.0"), or "".
	std::string entry = "index.screen.lisp";               ///< The screen it opens, a file in its folder.
	std::vector<std::string> themes;                       ///< Its own kits and themes: files merged into the screen.
	std::vector<AppCapability> capabilities;               ///< What it asks the person for.
	std::string models;                                    ///< A file of data models merged into the screen, or "".
	std::string queries;                                   ///< A file of what it reads from servers, or "".
	std::vector<std::pair<std::string, std::string>> seed; ///< Collection → its first records' file (JSON or CSV).
	std::vector<std::string> assets;                       ///< Its other files and folders, shipped with it.
	AppWeb web{};                                          ///< How a server serves it.
	std::string server;                                    ///< Its server's program, a file in its folder, or "".
	std::vector<AppClient> clients;                        ///< Its clients, each an app in a folder of its own.
};

/// Reads and checks an app's manifest: `{"format": "affrescoui-app", "version": 1, "id", "name",
/// "description", "icon", "release", "entry", "themes", "capabilities", "data": {"models", "queries", "seed"},
/// "assets", "web", "server", "clients", "infrastructure"}`, every path relative and inside the app's folder, every
/// capability with a reason, the release three numbers.
/// @param manifest The manifest.
/// @return What it says.
/// @throws DocumentError "AffrescoUI app: <place>: <problem>" if it isn't one.
[[nodiscard]] AppManifest parseApp(const json& manifest);

/// The capabilities a screen uses: its `connections`' origins (their sign-in's too), its `services`' roots and
/// `process` programs, its `audio`, the microphone if a `listen` step starts it, the assistant if a step anywhere is an
/// `ask`, files if one shows a file dialog
/// (`saveFile`, `openFile`, `export`, an image's open or save), its other `windows`, and its `channels`. The steps its
/// program's functions run count too, as their code names them (there an image's open doesn't say what it opens, and
/// isn't counted). Each has no reason.
/// @param document The screen, its includes merged.
/// @return Them, each once, in that order.
[[nodiscard]] std::vector<AppCapability> usedCapabilities(const json& document);

/// The capabilities a screen uses that its app doesn't declare (a folder declared written covers it read).
/// @param manifest The app.
/// @param document Its screen, its includes merged.
/// @return Their keys (AppCapability::key()), empty if every one is declared.
[[nodiscard]] std::vector<std::string> undeclaredCapabilities(const AppManifest& manifest, const json& document);

/// The manifest of a screen opened without one (a bare `.screen.json`): the id and name it is given, its
/// entry, and each capability it uses, with no reason.
/// @param id The id: the screen's name, made fit for one (appId()).
/// @param name Its name.
/// @param entry The screen file's name.
/// @param document The screen, its includes merged.
/// @return The manifest.
[[nodiscard]] AppManifest manifestOf(std::string id, std::string name, std::string entry, const json& document);

/// Makes a name fit for an app's id: lower case, every other character than a letter, a digit or '-' a '-',
/// at most 64 characters; "app" if nothing is left.
/// @param name The name ("Flow", "habit tracker").
/// @return The id ("flow", "habit-tracker").
[[nodiscard]] std::string appId(std::string_view name);

/// Whether a path is one inside an app's folder: relative, no part that is two dots, no backslash, colon or control
/// character, at most 1024 bytes.
/// @param path The path, as the manifest writes it.
/// @return Whether it is.
[[nodiscard]] bool insideApp(std::string_view path);

/// Whether a folder is one notation of an example: an app written twice is kept as `<example>/json` and
/// `<example>/lisp`, beside the `shared` folder of the examples and its own `assets`.
/// @param folder The folder.
/// @return Whether it is named so.
[[nodiscard]] bool isNotationFolder(const std::filesystem::path& folder);

/// The assets a screen's folder reads beside its own files: `<example>/assets`, which an example's two notations
/// have in common.
/// @param folder The screen's folder.
/// @return The folder, or empty if the screen's isn't a notation folder (isNotationFolder()).
[[nodiscard]] std::filesystem::path notationAssets(const std::filesystem::path& folder);

} // namespace affresco::format
