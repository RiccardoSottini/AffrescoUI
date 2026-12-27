#pragma once

/// @file
/// One app on several devices: DeviceHome shares a running screen with the devices connected to it, and DeviceMirror
/// is that screen on a device. The home keeps the only history, records and services; a device draws the app itself
/// (so its own size picks its form, and touch answers at once) and sends home what it changed.

#include "affresco/Screen.hpp"
#include "affresco/core/Channel.hpp"
#include "affresco/format/Portals.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco {

/// What came of asking a device for something (DeviceHome::continueOn(), DeviceHome::showPart()).
enum class DeviceAnswer : std::uint8_t {
	Sent,         ///< It was asked.
	NotConnected, ///< No device has that id, or it hasn't opened the app yet.
	Unsupported,  ///< The device runs an older version, which can't.
	Busy,         ///< The home shows something else than the app as it is: a proposal, or a past version.
	Hidden,       ///< A rule of the app keeps that part from devices.
	Missing       ///< The app has no such part now.
};

/// What the person at a device is in the middle of, and asks to go on with at the home. Its text is the device's: to
/// show as it is, never to run or to look anything up by.
struct ContinueOffer {
	std::string text{};     ///< The beginning of the text they are typing, on one line; empty for none.
	std::size_t places = 0; ///< How many places of the state come with it.
};

/// What a device shows of the app, and what it asks (DeviceHome::view()).
struct DeviceView {
	std::optional<std::string> part{};    ///< The name of the part it shows alone; std::nullopt for the whole app.
	std::optional<ContinueOffer> offer{}; ///< What its person asks to go on with here, until it is answered.
};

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
	/// Lets devices only use the app, for a home whose devices are visitors rather than its own person's: a change of
	/// the app is answered as refused, and so is a request to the assistant. Off by default.
	/// @param only Whether they may do nothing else.
	void setUseOnly(bool only);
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

	/// Hands a device what the person is in the middle of here: the places each device keeps for itself, the field with
	/// the focus with its text and its caret (never a password's text), and how far the lists are scrolled. Only from
	/// the person's own press, in the host's interface.
	/// @param id The device.
	/// @return Sent, or why not.
	DeviceAnswer continueOn(std::string_view id);
	/// Goes on here with what a device offered (DeviceView::offer): the person said yes, at the home. What it brings
	/// counts as written by a device; what doesn't fit the app any more is left out.
	/// @param id The device.
	/// @return Whether there was an offer, and the home shows the app as it is: false leaves the offer waiting.
	bool acceptContinue(std::string_view id);
	/// Drops what a device offered.
	/// @param id The device; one that offered nothing is ignored.
	void declineContinue(std::string_view id);
	/// Has a device show one part of the app alone, live, filling its window. Only from the person's own press, in the
	/// host's interface.
	/// @param id The device.
	/// @param part The part, as a cut gives it (Screen::portalPartAt()); its frame isn't used.
	/// @param name What to call it, for the person at either end.
	/// @return Sent, or why not. If the device can't show it, view() has the whole app again, and onView says so.
	DeviceAnswer showPart(std::string_view id, const format::PortalSpec& part, std::string name);
	/// Has a device show the whole app again.
	/// @param id The device; one that shows it already is ignored.
	void showWhole(std::string_view id);
	/// What a device shows, and what it offers.
	/// @param id The device.
	/// @return It; the whole app and no offer for one that isn't connected.
	[[nodiscard]] DeviceView view(std::string_view id) const;

	Signal<const std::string&> onGone; ///< A device's channel closed by itself (its id).
	/// A device's view() changed (its id): it is connected and can be handed something (continueOn()), it offers
	/// something, or its part is another.
	Signal<const std::string&> onView;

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

	/// Offers the home what the person is in the middle of here (see DeviceHome::continueOn()): it takes it once the
	/// person says yes there. Only from the person's own press, in the host's interface.
	/// @return Whether it was sent: false while the home isn't connected, or runs an older version.
	bool offerContinue();
	/// The part of the app this device shows alone.
	/// @return Its name; std::nullopt while it shows the whole app.
	[[nodiscard]] std::optional<std::string> part() const;
	/// Shows the whole app again, and tells the home.
	void leavePart();

	Signal<> onPart;                     ///< part() changed: the host shows, or hides, the way back to the whole app.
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
