#pragma once

/// @file
/// One app on several devices: DeviceHome shares a running screen with the devices connected to it, and DeviceMirror
/// is that screen on a device. The home keeps the only history, records and services; a device draws the app itself
/// (so its own size picks its form, and touch answers at once) and sends home what it changed.

#include "affresco/Screen.hpp"
#include "affresco/core/Channel.hpp"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco {

/// Shares a screen with devices. Each gets the document, the state, the records and the app's files when it
/// connects, then every commit and every change of the state and the records, and sends its own back. A change made
/// on a place someone else changed meanwhile is refused, and the device takes the home's value. Main thread only.
class DeviceHome {
public:
	/// Listens to the screen.
	/// @param screen The running screen, with its window; outlives this.
	explicit DeviceHome(Screen& screen);
	/// Closes every device's channel.
	~DeviceHome();
	DeviceHome(const DeviceHome&) = delete;
	DeviceHome& operator=(const DeviceHome&) = delete;
	DeviceHome(DeviceHome&&) = delete;
	DeviceHome& operator=(DeviceHome&&) = delete;

	/// Adds a device: the person's own, connected through a net::DeviceServer.
	/// @param channel Its channel.
	/// @param id Its id, unique; one already there is replaced (it connected again).
	void add(std::unique_ptr<Channel> channel, std::string id);
	/// Disconnects a device.
	/// @param id Its id; an unknown one is ignored.
	void remove(std::string_view id);
	/// The devices connected.
	/// @return Their ids, in the order they connected.
	[[nodiscard]] std::vector<std::string> devices() const;
	/// Whether undo() has something to take back.
	/// @return true if a device wrote records here since.
	[[nodiscard]] bool canUndo() const;
	/// Takes back what a device did to the records last, for the person at the home: their own undo never does.
	/// @return Whether it did; false if there was nothing, or if one of the records was changed since. That change
	/// stays then, and the next call goes to the one before.
	bool undo();

	Signal<const std::string&> onGone; ///< A device's channel closed by itself (its id).

private:
	struct State;
	std::shared_ptr<State> state_; ///< What it holds; the callbacks it leaves hold it weakly.
};

/// A home's screen on this device. It asks for the app when it is made, opens it, and keeps it in line with the home.
/// Its document, state and records live in memory only. Main thread only.
class DeviceMirror {
public:
	/// Receives the screen, before its window is made, for the host to grant what a mirror may have.
	using Opened = std::function<void(Screen& screen)>;

	/// Asks the home for its app.
	/// @param channel The channel to it (net::openDeviceLink()).
	/// @param onOpened Runs once for each screen it opens: the first, and again if the app has to be opened anew (its
	/// home was started again, or shares other places now). The screen before is gone by then: destroy its window in
	/// it.
	/// @param shared A folder of files this device came with (the engine's fonts), used in place of the home's when
	/// they are the same; empty for none.
	explicit DeviceMirror(std::unique_ptr<Channel> channel, Opened onOpened, std::filesystem::path shared = {});
	/// Ends the screen.
	~DeviceMirror();
	DeviceMirror(const DeviceMirror&) = delete;
	DeviceMirror& operator=(const DeviceMirror&) = delete;
	DeviceMirror(DeviceMirror&&) = delete;
	DeviceMirror& operator=(DeviceMirror&&) = delete;

	/// The screen; nullptr until the home answered.
	[[nodiscard]] Screen* screen() noexcept;
	/// The app's name, for a title.
	/// @return It; empty until the home answered, or if the app has none.
	[[nodiscard]] std::string appName() const;
	/// Goes on over a new channel after the last one closed: the screen stays, and takes the home's values now.
	/// @param channel The new channel.
	void reconnect(std::unique_ptr<Channel> channel);

	Signal<> onClosed;                   ///< The channel closed: the screen still shows, and its changes wait.
	Signal<const std::string&> onFailed; ///< The home's app can't be opened here (why, for the person).
	/// Something the person should know, in a sentence: a change of the app waits for approval at the home, was
	/// accepted or refused; or what they did here was dropped, as someone changed the same thing meanwhile.
	Signal<const std::string&> onNotice;

private:
	struct State;
	std::shared_ptr<State> state_; ///< What it holds; the callbacks it leaves hold it weakly.
};

} // namespace affresco
