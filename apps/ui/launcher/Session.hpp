#pragma once

/// @file
/// host::Session: one app that affrescoui_launcher has open, or the Launcher itself, in a window of the process's
/// one Application, with everything that is the app's own: its screen and grants, its assistant, its changes window,
/// its lens chooser, its portals, and the peers on its own socket folder.

#include "ChangesWindow.hpp"
#ifndef __EMSCRIPTEN__
#include "Devices.hpp"
#endif
#include "Draw.hpp"
#include "Forms.hpp"
#include "HostOptions.hpp"
#include "Lenses.hpp"
#include "Style.hpp"
#include "Portals.hpp"
#include "Sculpt.hpp"
#include "Toolbox.hpp"
#include "Opened.hpp"
#include "Permissions.hpp"
#ifndef __EMSCRIPTEN__
#include "EditorPort.hpp"
#endif

#include <affresco/affresco.hpp>
#include <affresco/intelligence/Intelligence.hpp>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace host {

/// Whether this is a plain screenshot run (AFFRESCOUI_SCREENSHOT without AFFRESCOUI_SCREENSHOT_AFTER), which
/// draws one frame and exits.
[[nodiscard]] bool firstFrameOnly();

/// One app the host has open, or the Launcher: its screen in a window of the application, with what this run grants
/// it and nothing another app was granted. Its channels reach only its own socket folder, its peers connect there,
/// its history and data are its own in the data folder, and its assistant is its own. Destroying it closes its
/// portals, then destroys its window and the windows that share its context (its changes window, its "windows"
/// section's). Main thread only.
class Session {
public:
	/// Grants the Launcher's own (the screen opened without a file): its folders, programs and packages.
	using GrantOwn = std::function<void(affresco::Screen& screen)>;

	/// Opens the app in a window, and lets peers change it.
	/// @param application The application; outlives this.
	/// @param opened The app.
	/// @param options Its command line: its data and socket folders, its mode, its first request.
	/// @param allowed What the person allowed the app.
	/// @param grantOwn The Launcher's own grants, for the screen opened without a file; empty for none.
	/// @param portalCount The portals the process has open, which an app's portals count in; outlives this.
	/// @throws std::exception If the screen, a plugin or a socket can't be opened, or a grant is refused: then
	/// nothing of it is left open.
	Session(affresco::Application& application, const Opened& opened, const Options& options, const Allowed& allowed,
	        const GrantOwn& grantOwn, PortalCount& portalCount);
	/// Closes the app: its portals, peers, assistant and screen, then destroys its window.
	~Session();

	Session(const Session&) = delete;            ///< It owns a window.
	Session& operator=(const Session&) = delete; ///< It owns a window.
	Session(Session&&) = delete;                 ///< Its screen's calls hold it.
	Session& operator=(Session&&) = delete;      ///< Its screen's calls hold it.

	/// The app's window.
	[[nodiscard]] affresco::Window& window() const noexcept { return *window_; }
	/// The app's screen.
	[[nodiscard]] affresco::Screen& screen() noexcept { return *screen_; }
	/// The app's portals.
	/// @return Them, or nullptr for the Launcher, a browser tab or a screenshot run, which have none.
	[[nodiscard]] Portals* portals() const noexcept { return portals_.get(); }
	/// Brings the app's window to the front, shown again if it was hidden while its portals live.
	void show();

	/// Sends a request to the app's assistant as the person's, once the loop runs (the host's --ask): runs the
	/// assistant add-on's `assistant.start` with `{ "text": … }`. Nothing if the session has gone by then.
	/// @param text The request.
	void ask(std::string text);

private:
	/// Opens the person's tools on the app: its lenses, Sculpt, a drawing's ink over a preview, forms, portals (an
	/// app's only, where it has windows) and the Toolbox over them, then posts its portals' return to where they were.
	/// @param screen The app's screen.
	/// @param opened The app.
	/// @param options The command line.
	/// @param portalCount The portals the process has open.
	void openTools(affresco::Screen& screen, const Opened& opened, const Options& options, PortalCount& portalCount);
	/// Offers where a part the person just cut out goes (Devices::offerPart()): its portal closes once a device shows
	/// it.
	/// @param part The part, in the app's window.
	void offerPart(const affresco::format::PortalPart& part);
#ifndef __EMSCRIPTEN__
	/// Offers "Open on another device" (Devices.hpp) on an app, never on the Launcher nor in a hidden or a screenshot
	/// run. Nothing listens until the person opens its panel. In a build for tests (the CMake option
	/// AFFRESCOUI_TEST_DEVICES), a hidden run with AFFRESCOUI_DEVICES_TEST set opens the panel by itself, listening on
	/// 127.0.0.1 alone, and says each code's address on the terminal.
	/// @param opened The app.
	/// @param options The command line.
	void offerDevices(const Opened& opened, const Options& options);
#endif
	/// Closes what it opened, newest first, and destroys its window.
	void close() noexcept;

	affresco::Application& application_; ///< The application.
	/// Its agent, a peer of the screen: declared before it, as it must outlive it.
	std::unique_ptr<affresco::intelligence::HostAssistant> assistant_;
	std::optional<affresco::Screen> screen_; ///< The app's screen.
	affresco::Window* window_ = nullptr;     ///< Its window, once made.
	std::unique_ptr<ChangesWindow> changes_; ///< Its changes window's calls and shortcut, or nullptr.
	std::unique_ptr<Lenses> lenses_;         ///< Its lens chooser, or nullptr on a screenshot run.
	std::unique_ptr<Forms> forms_;           ///< Its form chooser, or nullptr on a screenshot run.
	std::unique_ptr<Portals> portals_;       ///< Its portals, or nullptr where it has none (portals()).
	std::unique_ptr<Style> style_;           ///< Its Style tool, or nullptr on a screenshot run.
	std::unique_ptr<Toolbox> toolbox_;       ///< Its Toolbox's tools, or nullptr on a screenshot run.
	std::unique_ptr<Sculpt> sculpt_;         ///< Its sculpting, following the tool, or nullptr on a screenshot run.
	std::unique_ptr<Draw> draw_; ///< A drawing's ink over the proposal previewed, or nullptr on a screenshot run.
#ifndef __EMSCRIPTEN__
	std::unique_ptr<Devices> devices_;       ///< Its "Open on another device", or nullptr where there is none.
	std::unique_ptr<EditorPort> editorPort_; ///< Its nREPL port file, with --nrepl; goes before the screen.
#endif
	std::shared_ptr<bool> alive_ = std::make_shared<bool>(true); ///< Lets a posted request know it is still there.
};

} // namespace host
