#pragma once

/// @file
/// An app of another computer in a window of this one: the host's window that takes the link (join.screen.json, or
/// .lisp), the app's window once it arrives, and the mark in it that says where the app runs. Only the host opens one,
/// from the command line (--join) or from the person's own press in the Launcher.

#include <affresco/affresco.hpp>

#include <filesystem>
#include <memory>
#include <string>

namespace host {

/// One app joined, or about to be. The app draws in its own window here and does what any of its devices may: it has
/// nothing of this computer's (limitMirrored()), no sockets, no tools and nothing on disk, and the ticket that connects
/// it again goes with this object. Main thread only.
class Joined {
public:
	/// Opens the window that takes the link.
	/// @param application The application; outlives this.
	/// @param panel The window's screen file (hostScreenFile(), "join").
	/// @param shared The files every app shares that this program came with.
	/// @param link A link to join with at once, or empty for the person to paste one.
	/// @throws std::exception If the window can't be opened.
	Joined(affresco::Application& application, std::filesystem::path panel, std::filesystem::path shared,
	       const std::string& link);
	/// Leaves the app, and closes its windows.
	~Joined();
	Joined(const Joined&) = delete;            ///< It owns windows.
	Joined& operator=(const Joined&) = delete; ///< It owns windows.

	/// Brings what it shows to the front: the window that takes the link, else the app.
	void show();
	/// Whether no app shows yet, so that asking to join one leads to this window.
	[[nodiscard]] bool waiting() const noexcept;
	/// Hears that a window of the application closed.
	/// @param window The window.
	/// @return Whether this is over: nothing of it shows any more, and its owner lets it go.
	[[nodiscard]] bool closed(const affresco::Window& window);

private:
	struct State;
	std::shared_ptr<State> state_; ///< What it holds; the tasks it leaves hold it weakly.
};

} // namespace host
