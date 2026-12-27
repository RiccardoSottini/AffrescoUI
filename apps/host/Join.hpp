#pragma once

/// @file
/// Joining an app that runs on another computer: the link the person gives, checked and connected with, and what
/// became of it, for the host's window "Join a running app" to show (examples/shared/host/join.screen.json, or .lisp).
/// No window and no network of its own: Joined.hpp has them, and tests give fakes.

#include "MirroredApp.hpp"

#include <affresco/affresco.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace host {

/// Where joining an app has come to.
enum class JoinState : std::uint8_t {
	Idle,       ///< No link was given yet.
	Empty,      ///< What was given is empty.
	NotALink,   ///< What was given isn't a link to a running app.
	NotPrivate, ///< The link leads outside the local network.
	NoCode,     ///< The link lost its code, or part of it.
	Connecting, ///< The other computer is being asked.
	Away,       ///< The other computer doesn't answer; it is asked again by itself.
	Expired,    ///< The link was used before, or is older than its two minutes.
	Failed,     ///< The app can't be opened here (Join::why()).
	Open,       ///< The app shows, and follows its computer.
	Lost,       ///< The app shows, and its connection is tried again by itself.
	Ended       ///< The app shows still, but its computer doesn't take this one any more: a new link is needed.
};

/// Joins one app: from the link the person gives until the app is left. The link and the ticket that comes after it are
/// secrets: they are kept in memory only, never logged, and status() has neither. Main thread only.
class Join {
public:
	/// Joins nothing yet.
	/// @param page How it connects and waits (MirrorPage::open, probe and after); the rest is this one's own.
	/// @param arrived Receives the app's screen, before its window is made (MirroredAppEvents::arrived).
	/// @param shared The files every app shares that this program came with.
	Join(MirrorPage page, std::function<void(affresco::Screen& screen)> arrived, std::filesystem::path shared);
	~Join() = default;
	Join(const Join&) = delete;            ///< The link's callbacks refer to it.
	Join& operator=(const Join&) = delete; ///< The link's callbacks refer to it.

	/// Joins with a link, if it is one: state() says so at once. An app that shows goes on with the new link.
	/// @param link What the person gave: anything.
	void start(std::string_view link);
	/// Hears that the app shows (after `arrived`).
	void opened();
	/// Hears that the person looks at the app again: a lost connection is tried at once.
	void woken() { app_.woken(); }

	/// Where it has come to.
	[[nodiscard]] JoinState state() const noexcept { return state_; }
	/// Why the app can't be opened here, for JoinState::Failed.
	/// @return It, for the person; empty in any other state.
	[[nodiscard]] const std::string& why() const noexcept { return why_; }
	/// The app, once the other computer was asked.
	/// @return It, or nullptr.
	[[nodiscard]] affresco::DeviceMirror* mirror() noexcept { return app_.mirror(); }
	/// What the window shows.
	/// @return `{"state", "why"}`: the state "idle", "empty", "notALink", "notPrivate", "noCode", "connecting", "away",
	/// "expired", "failed", "open", "lost" or "ended".
	[[nodiscard]] affresco::json status() const;

	affresco::Signal<> onChanged;                  ///< state() changed.
	affresco::Signal<const std::string&> onNotice; ///< A sentence the person should read in passing.
	affresco::Signal<> onPart;                     ///< The part of the app shown alone changed.

private:
	/// Goes to a state, and says so.
	/// @param state It.
	/// @param why See why().
	void become(JoinState state, std::string why = {});
	/// Hears how the connection is.
	/// @param state It.
	void linked(MirrorState state);
	/// What the app tells of itself.
	/// @param arrived See the constructor.
	/// @return It.
	MirroredAppEvents events(std::function<void(affresco::Screen& screen)> arrived);
	/// What the connection works with: what the constructor was given, telling this how it is.
	/// @param page What it was given.
	/// @return It.
	MirrorPage telling(MirrorPage page);

	JoinState state_ = JoinState::Idle; ///< See state().
	std::string why_;                   ///< See why().
	bool shown_ = false;                ///< Whether the app has shown.
	MirroredApp app_;                   ///< The app, and the connection to its computer.
};

/// Gives the window's screen what it calls: `join.status`, `join.start {link}` (only from the person's own press) and
/// `join.close`, the first two answering with Join::status(). The window's screen is the host's own and nobody connects
/// to it.
/// @param panel The window's screen, not yet built.
/// @param join What it shows and starts; outlives the screen.
/// @param close Closes the window.
void giveJoinCalls(affresco::Screen& panel, Join& join, std::function<void()> close);

} // namespace host
