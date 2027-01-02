#pragma once

/// @file
/// Joining an app that runs on the person's computer: with a code's link, or with what an earlier time left. It has no
/// window and no network of its own (Network), so tests give fakes. A link and a ticket are secrets: the document and
/// the logs never have them, and only the phone's own store keeps one.

#include "MirroredApp.hpp"

#include <affresco/affresco.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace player {

/// Where joining an app has come to.
enum class JoinStage : std::uint8_t {
	Idle,       ///< Nothing is asked.
	Connecting, ///< The computer is being asked.
	Expired,    ///< The code was used, or is too old; or the computer forgot this device.
	NotFound,   ///< The computer doesn't answer.
	Failed,     ///< The app can't be opened here (Joining::detail()).
	NotALink,   ///< What was read or pasted isn't a link to a running app.
	CameraOff,  ///< The person doesn't let the player use the camera.
	Open,       ///< The app shows, and follows its computer.
	Lost,       ///< The app shows, and its connection is tried again by itself.
	Ended       ///< The app shows still, but its computer doesn't take this device any more.
};

/// What the player's document calls a stage (`state.view.joining`).
/// @param stage The stage.
/// @return Its name; "idle" for those in which the app shows, not the player's screen.
[[nodiscard]] const char* nameOf(JoinStage stage) noexcept;

/// The computer to connect to again.
struct KnownComputer {
	std::string address{}; ///< Its address, without a code.
	std::string ticket{};  ///< What it gave this device: a secret.
	std::string app{};     ///< The name of the app that was open there.

	/// Whether there is one.
	/// @return It.
	[[nodiscard]] explicit operator bool() const noexcept { return !address.empty() && !ticket.empty(); }
	/// It as one text, for the phone's store.
	/// @return It.
	[[nodiscard]] std::string text() const;
	/// It from text().
	/// @param text The text; anything.
	/// @return It, or an empty one.
	[[nodiscard]] static KnownComputer read(const std::string& text);
};

/// Where a KnownComputer is kept (Phone::readSecret() and the two after it).
struct SecretStore {
	std::function<std::string()> read{};            ///< What is kept, or empty.
	std::function<void(const std::string&)> keep{}; ///< Keeps a text in place of the one before.
	std::function<void()> forget{};                 ///< Deletes it.
};

/// Joins one app at a time. Main thread only.
class Joining {
public:
	/// Joins nothing yet.
	/// @param network How it connects and waits (host::MirrorPage::open, probe and after); the rest is its own.
	/// @param store Where the computer to connect to again is kept.
	/// @param shared The files every app shares that the program came with.
	Joining(host::MirrorPage network, SecretStore store, std::filesystem::path shared);
	~Joining();
	Joining(const Joining&) = delete;            ///< The connection's callbacks refer to it.
	Joining& operator=(const Joining&) = delete; ///< The connection's callbacks refer to it.

	/// Joins with a link: what the camera read, the clipboard holds or the system opened the player with. Anything but
	/// a link to an app on the local network is refused, and nothing is connected to.
	/// @param text The text: anything.
	void start(const std::string& text);
	/// Whether a text is a link start() would connect with.
	/// @param text The text: anything.
	/// @return It.
	[[nodiscard]] static bool isLink(const std::string& text);
	/// Connects to the computer joined before.
	void again();
	/// Forgets the computer joined before, and ends a connection under way.
	void forget();
	/// Leaves the app, or stops asking for one.
	void stop();
	/// Hears that the camera isn't the player's to use.
	void cameraOff();
	/// Hears that the app shows (after `onArrived`).
	void opened();
	/// Hears that the person looks at the player again: a lost connection is tried at once.
	void woken();

	/// Where it has come to.
	/// @return It.
	[[nodiscard]] JoinStage stage() const noexcept { return stage_; }
	/// Why the app can't be opened here, for JoinStage::Failed.
	/// @return It, for the person; empty otherwise.
	[[nodiscard]] const std::string& detail() const noexcept { return detail_; }
	/// The app of the computer to connect to again, or empty for none.
	/// @return Its name.
	[[nodiscard]] std::string knownApp() const;
	/// The app, once the computer was asked.
	/// @return It, or nullptr.
	[[nodiscard]] affresco::DeviceMirror* mirror() noexcept { return app_ ? app_->mirror() : nullptr; }

	std::function<void()> onChanged{}; ///< stage() changed.
	/// The app's screen arrived, and again if the computer opened it anew: the screen before is gone by then.
	std::function<void(affresco::Screen&)> onArrived{};
	std::function<void(const std::string&)> onNotice{}; ///< A sentence the person should read in passing.
	std::function<void()> onPart{};                     ///< The part of the app shown alone changed.

private:
	/// Starts asking a computer.
	/// @param url Its address, with a code or without.
	/// @param ticket Its ticket, or empty with a code.
	void connect(const std::string& url, const std::string& ticket);
	/// Goes to a stage, and says so.
	/// @param stage It.
	/// @param detail See detail().
	void become(JoinStage stage, const std::string& detail = {});
	/// Ends the connection for good, and says why.
	/// @param stage It.
	/// @param detail See detail().
	void end(JoinStage stage, const std::string& detail = {});
	/// Hears how the connection is.
	/// @param state It.
	void linked(host::MirrorState state);
	/// Runs a task on a turn of its own, unless another connection was started by then.
	/// @param task The task.
	void later(std::function<void()> task);

	host::MirrorPage network_;               ///< See the constructor.
	SecretStore store_;                      ///< See the constructor.
	std::filesystem::path shared_;           ///< See the constructor.
	KnownComputer known_;                    ///< The computer to connect to again.
	std::string address_;                    ///< The address asked now, without its code.
	JoinStage stage_ = JoinStage::Idle;      ///< See stage().
	std::string detail_;                     ///< See detail().
	bool shown_ = false;                     ///< Whether the app shows.
	std::shared_ptr<int> attempt_;           ///< Which connection this is; tasks hold it weakly.
	std::unique_ptr<host::MirroredApp> app_; ///< The app, and the connection to its computer.
};

} // namespace player
