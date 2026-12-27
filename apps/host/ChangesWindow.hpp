/// @file
/// The host's window on a change: what a proposal or a commit changes, file by file (VERSION_CONTROL.md, "The
/// changes, file by file"). It is the host's own screen, fed only by the host from the version control, so nothing in
/// the change it shows can alter it: while a proposal is previewed the running app's document is that proposal.

#pragma once

#include <affresco/affresco.hpp>

#include <filesystem>
#include <memory>

namespace host {

/// Opens the window when the app asks (`{"call": "changes.open"}`) or the person presses Ctrl+Shift+D
/// (Cmd+Shift+D on macOS), which works whatever a previewed proposal has done to the app's own buttons. The app may
/// name the change: `{"commit": id}` on main, `{"proposal": n}` open, or `{"proposal": n, "head": id}` closed without
/// being merged, shown read-only; one the history doesn't have leaves the change shown as it is. With
/// `{"source": at, "line": n}` the app asks for its Source page instead: where a node is written (Screen::source()),
/// read from the versioned document, with the line marked and the commit that last changed it. The page reads; it
/// never edits, runs or evaluates the text. Its strip plays the app's history, each commit's document with today's
/// state, for the person only (VERSION_CONTROL.md, "The history film").
///
/// Its screen shows a change with its files, or in words alone, as the person chose for every app
/// (affresco::intelligence::registerAssistantView()), and asks again each time it lists the changes.
class ChangesWindow {
public:
	/// Makes the calls and the shortcut available to an app.
	/// @param app The application.
	/// @param screen The app's screen; must outlive this.
	/// @param window The app's window; must outlive this.
	/// @param file The window's screen file (examples/shared/host/changes.screen.json, or .lisp: hostScreenFile()).
	/// @param dataDir The data folder, where the person's choice of view is kept; empty for none: the files are shown.
	ChangesWindow(affresco::Application& app, affresco::Screen& screen, affresco::Window& window,
	              std::filesystem::path file, std::filesystem::path dataDir);
	/// Shows the app as it is now again, if the film showed a past version.
	~ChangesWindow();

	ChangesWindow(const ChangesWindow&) = delete;            ///< It holds a connection to the window's keys.
	ChangesWindow& operator=(const ChangesWindow&) = delete; ///< It holds a connection to the window's keys.

	/// The window's screen, once it has been opened; for tests.
	/// @return It, or nullptr.
	[[nodiscard]] affresco::Screen* opened() const noexcept;

private:
	struct Impl;
	std::unique_ptr<Impl> impl_; ///< What it holds.
};

} // namespace host
