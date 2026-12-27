#pragma once

/// @file
/// An app of another computer, as this device shows it: the connection kept (MirrorLink) and the screen it brings
/// (DeviceMirror), joined. The browser's page, the player and the launcher give it their network, their words and
/// their window.

#include "MirrorLink.hpp"

#include <affresco/DeviceSync.hpp>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace host {

/// What a MirroredApp tells whoever shows it, on the main thread.
struct MirroredAppEvents {
	/// A screen arrived, its limits set (limitMirrored()): the first, and again if the app was opened anew. The screen
	/// before is gone by then, so its window goes too. MirroredApp::opened() follows, once the new one shows.
	std::function<void(affresco::Screen& screen)> arrived{};
	std::function<void(const std::string& why)> failed{};  ///< The app can't be opened here: why, for the person.
	std::function<void(const std::string& what)> notice{}; ///< A sentence the person should read in passing.
	std::function<void()> part{};                          ///< The part shown alone changed (DeviceMirror::part()).
};

/// Shows an app that runs on another computer, for as long as it lives. Main thread only.
class MirroredApp {
public:
	/// Connects nothing yet.
	/// @param page What the connection works with; its `use` is this one's own.
	/// @param events Who shows the app.
	/// @param shared The files every app shares that this program came with (DeviceMirror); empty for none.
	MirroredApp(MirrorPage page, MirroredAppEvents events, std::filesystem::path shared);
	/// Leaves the app: its window goes after it.
	~MirroredApp();
	MirroredApp(const MirroredApp&) = delete;            ///< Its callbacks refer to it.
	MirroredApp& operator=(const MirroredApp&) = delete; ///< Its callbacks refer to it.

	/// Connects with the page's code or ticket.
	void connect();
	/// Connects with another code, in place of the connection it had: an app that shows already goes on with it.
	/// @param url The address, with its code.
	void join(const std::string& url);
	/// Hears that the app shows.
	void opened();
	/// Hears that the person looks at it again: a lost connection is tried at once.
	void woken();
	/// The app, once a connection was made.
	/// @return It, or nullptr.
	[[nodiscard]] affresco::DeviceMirror* mirror() noexcept { return mirror_.get(); }

private:
	/// Gives the app a new connection: its first asks for the app, the ones after go on with it.
	/// @param channel The connection.
	void use(std::unique_ptr<affresco::Channel> channel);

	MirrorPage page_;                                ///< What the connection works with, its code and ticket aside.
	MirroredAppEvents events_;                       ///< Who shows the app.
	std::filesystem::path shared_;                   ///< See the constructor.
	std::optional<MirrorLink> link_;                 ///< Keeps it connected.
	std::unique_ptr<affresco::DeviceMirror> mirror_; ///< The app, once a connection was made.
	bool shown_ = false;                             ///< Whether the app shows (opened()).
	std::shared_ptr<bool> alive_;                    ///< Lets a task that waits know this is still there.
};

} // namespace host
