#pragma once

/// @file
/// The host's "Open on another device": the panel with the code that opens an app on the person's other device, as a
/// picture to scan and as a link to paste; the devices connected, with what each shows; and what goes between them and
/// this computer: going on there or here with what the person is doing, and a part of the app shown alone on a device
/// (which Sculpt's Cut out offers too). The panel is a window of the host's own
/// (examples/shared/host/devices.screen.json, or .lisp), opened by the person's own press only, so no document, peer or
/// agent can open, read or draw over it. Nothing listens before it opens for the first time, nor once the person stops
/// sharing or the app closes. How it reaches the network and the running app is in DevicesLink.hpp.

#include <affresco/DeviceSync.hpp>
#include <affresco/affresco.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace host {

/// The most bytes of a device's name the panel shows; a longer one is cut at a character's start.
inline constexpr std::size_t maxDeviceNameBytes = 64;
/// The most bytes of the text a device offers to go on with the panel shows.
inline constexpr std::size_t maxOfferTextBytes = 160;

/// Why nothing can be shared.
enum class ShareProblem : std::uint8_t {
	None,      ///< Nothing is in the way.
	NoSite,    ///< The page a phone opens (the browser build) isn't there (deviceSite()).
	NoNetwork, ///< This computer has no local network address.
	Refused    ///< The system refused to listen.
};

/// A device that came, as its link tells it.
struct DeviceArrival {
	std::string id{};   ///< The same each time the device comes back.
	std::string name{}; ///< What its browser calls it; never trusted.
};

/// What a started link tells of, on the main thread, until it is stopped.
struct DeviceEvents {
	std::function<void(DeviceArrival)> arrived{}; ///< A device came, or came back.
	std::function<void(std::string)> gone{};      ///< A device's connection closed by itself (its id).
	std::function<void(std::string)> viewed{};    ///< What a device shows, or offers, changed (its id).
};

/// How DeviceShare reaches the network and the app (deviceShareLink() makes the real one; tests give fakes). Every
/// function runs on the main thread. Those after `now` may be unset: no device can do it.
struct DeviceShareLink {
	std::function<ShareProblem(DeviceEvents)> start{}; ///< Starts listening. Returns what is in the way.
	std::function<std::string()> newCode{};            ///< Makes a code, the one before it useless; empty: no network.
	std::function<void()> endCode{};                   ///< Makes the code useless.
	std::function<bool()> codeLive{};                  ///< Whether the code can still be used.
	std::function<void(const std::string&)> forget{};  ///< Disconnects a device for good, by its id.
	std::function<bool()> canUndo{}; ///< Whether a device wrote records undo would take back; unset: never.
	std::function<void()> undo{};    ///< Takes back what a device did to the app's records last.
	std::function<void()> stop{};    ///< Disconnects every device and stops listening.
	std::function<std::chrono::steady_clock::time_point()> now{}; ///< The time.
	std::chrono::seconds codeLifetime{120};                       ///< How long a code lives.
	/// Goes on at a device with what the person is doing here (DeviceHome::continueOn()).
	std::function<affresco::DeviceAnswer(const std::string& id)> continueOn{};
	/// Goes on here with what a device offered (DeviceHome::acceptContinue()).
	std::function<bool(const std::string& id)> acceptContinue{};
	std::function<void(const std::string& id)> declineContinue{}; ///< Drops what a device offered.
	/// Shows a part of the app alone on a device (DeviceHome::showPart()).
	std::function<affresco::DeviceAnswer(const std::string& id, const affresco::format::PortalSpec& part,
	                                     const std::string& name)>
	    showPart{};
	std::function<void(const std::string& id)> showWhole{};            ///< Shows the whole app on it again.
	std::function<affresco::DeviceView(const std::string& id)> view{}; ///< What a device shows, and offers.
};

/// What became of the last thing the person asked of a device, for the panel to say (DeviceShare::status()).
enum class DeviceOutcome : std::uint8_t {
	None,         ///< Nothing was asked, or there is nothing to say of it.
	Continued,    ///< It goes on there.
	Taken,        ///< What it offered goes on here.
	NotTaken,     ///< Nothing of what it offered fits the app any more.
	Shown,        ///< It shows the part.
	NotConnected, ///< It isn't connected now.
	Unsupported,  ///< The page open on it is of an older version.
	Busy,         ///< This window shows a proposal or a past version, not the app as it is.
	Hidden,       ///< The app keeps that part on this computer.
	Missing       ///< The app has no such part now.
};

/// What is shared of one app: the code, and the devices that came. It listens from the first open() until stop(), or
/// until close() leaves nothing to listen for. No window: Devices shows it. Main thread only.
class DeviceShare {
public:
	/// A device that came since sharing started.
	struct Device {
		std::string id{};   ///< Its id.
		std::string name{}; ///< Its name, plain text of at most maxDeviceNameBytes; "Device" for none.
		bool here = false;  ///< Whether it is connected now; else it can come back by itself.
	};
	/// What became of the last thing asked of a device.
	struct Told {
		DeviceOutcome outcome = DeviceOutcome::None; ///< It.
		std::string name{};                          ///< The device's name.
	};

	/// Shares nothing yet.
	/// @param link How it reaches the network and the app.
	/// @param app The app's name, which the panel shows.
	DeviceShare(DeviceShareLink link, std::string app);
	/// Stops.
	~DeviceShare();
	DeviceShare(const DeviceShare&) = delete;            ///< The link's callbacks refer to it.
	DeviceShare& operator=(const DeviceShare&) = delete; ///< The link's callbacks refer to it.

	/// Makes a new code, starting to listen first if nothing does. What is in the way, if anything, is in status().
	void open();
	/// Ends the code. Devices stay, and with none nothing listens any more.
	void close();
	/// Disconnects a device for good: it needs a new code to come back.
	/// @param id Its id; an unknown one is ignored.
	void forget(std::string_view id);
	/// Takes back what a device did to the app's records last, unless they were changed since.
	void undo();
	/// Goes on at a device with what the person is doing here. Only from the person's own press; told() says what came
	/// of it, as of the four after it.
	/// @param id Its id; an unknown one is ignored.
	void continueOn(std::string_view id);
	/// Goes on here with what a device offered. Only from the person's own press.
	/// @param id Its id; an unknown one, or one that offers nothing, is ignored.
	void accept(std::string_view id);
	/// Drops what a device offered.
	/// @param id Its id; an unknown one is ignored.
	void decline(std::string_view id);
	/// Shows a part of the app alone on a device. Only from the person's own press.
	/// @param id Its id; an unknown one is ignored.
	/// @param part The part (Screen::portalPartAt()).
	/// @param name What the person calls it.
	/// @return Whether the device was asked.
	bool showPart(std::string_view id, const affresco::format::PortalSpec& part, const std::string& name);
	/// Shows the whole app on a device again: the part it showed alone is back here.
	/// @param id Its id; an unknown one is ignored.
	void bringBack(std::string_view id);
	/// Leaves told() unsaid from now on: the person had the time to read it.
	void hush();
	/// Ends the code, disconnects every device and stops listening.
	void stop();

	/// The devices that came, in order, connected now or able to come back.
	[[nodiscard]] const std::vector<Device>& devices() const noexcept { return devices_; }
	/// The first device that offers to go on here with what its person was doing.
	/// @return It, or nullptr while none does.
	[[nodiscard]] const Device* offering() const;
	/// What became of the last thing asked of a device.
	[[nodiscard]] const Told& told() const noexcept { return told_; }
	/// Whether something listens.
	[[nodiscard]] bool sharing() const noexcept { return sharing_; }
	/// Whether there is a code that can still be used.
	[[nodiscard]] bool codeLive() const;
	/// What the panel shows.
	/// @return `{"state", "app", "address", "left", "sharing", "undo", "told": {"what", "name"}, "devices": [{"id",
	/// "name", "here", "part", "offers", "text"}]}`: "undo" says whether undo() has something to take back, the state
	/// is "code" (with its address and its seconds left), "used", "expired", "stopped", "noSite", "noNetwork" or
	/// "refused", "what" names told() ("" for nothing), "part" is the part the device shows alone ("" for the whole
	/// app), and "offers" says whether it offers to go on here, with the "text" being typed there ("" for none).
	[[nodiscard]] affresco::json status() const;

	/// A device came or went, shows or offers something else, or sharing started or stopped.
	affresco::Signal<> onChanged;

private:
	/// Takes a device that came, in place of the one it was.
	/// @param device It.
	void arrived(DeviceArrival device);
	/// Notes that a device's connection closed.
	/// @param id Its id.
	void gone(const std::string& id);
	/// The device with an id.
	/// @param id It.
	/// @return It, or nullptr.
	[[nodiscard]] const Device* known(std::string_view id) const;
	/// What a device shows, and offers.
	/// @param device It.
	/// @return It; the whole app and nothing for one that isn't connected.
	[[nodiscard]] affresco::DeviceView viewOf(const Device& device) const;
	/// Notes what became of something asked of a device, and tells.
	/// @param device It.
	/// @param outcome What.
	void tell(const Device& device, DeviceOutcome outcome);
	/// Stops listening, without telling anyone.
	void end();

	DeviceShareLink link_;                       ///< How it reaches the network and the app.
	std::string app_;                            ///< The app's name.
	std::string address_;                        ///< The code's address; empty for none.
	std::chrono::steady_clock::time_point made_; ///< When the code was made.
	std::vector<Device> devices_;                ///< See devices().
	Told told_;                                  ///< See told().
	ShareProblem problem_ = ShareProblem::None;  ///< What is in the way.
	bool sharing_ = false;                       ///< See sharing().
	bool used_ = false;                          ///< Whether the last code was used.
	/// Lets a callback of the link know whether this is still there, and still the same sharing.
	std::shared_ptr<bool> alive_;
};

/// Gives the panel's screen what it calls: devices.status and devices.close, and devices.newCode, continue, accept,
/// decline, bringBack, disconnect (each of these five with `{"id"}`), undo and stop, which answer only the person's own
/// press in the panel (Screen::personPressing()). All but close answer with DeviceShare::status(). The panel's screen
/// is the host's own and nobody connects to it.
/// @param panel The panel's screen, not yet built.
/// @param share What it shows and changes; outlives the screen.
/// @param close Closes the panel.
void giveDeviceCalls(affresco::Screen& panel, DeviceShare& share, std::function<void()> close);

/// What the mark over the app's window says while devices are connected or can come back, and where a press leads:
/// that one offers to go on here, that one couldn't be asked what the person asked from the app, else how many there
/// are.
/// @param share What is shared.
/// @param locale The person's language (affresco::format::systemLocale()).
/// @return It.
[[nodiscard]] std::string deviceMarkText(const DeviceShare& share, std::string_view locale);

/// The folder of the browser build a phone is given: the one named on the command line, else `device-site` beside the
/// program (a release), else `build-web/site` in the source tree the program was built from (tools/web/build.sh).
/// @param given The folder named (--device-site), which is used or nothing is; empty for none.
/// @param program The folder of the running program.
/// @param source The source tree, or empty in a release.
/// @return The first that holds the page `device.html`; empty if none does.
[[nodiscard]] std::filesystem::path deviceSite(const std::filesystem::path& given, const std::filesystem::path& program,
                                               const std::filesystem::path& source);

/// "Open on another device" for one app's window. Mod+Shift+Y (Mod being Cmd on macOS and Ctrl elsewhere) opens the
/// panel, from the person's own press only and unless a binding of the app took the chord; so does "Devices" in the
/// system's menu bar, in an app that has one. Closing the panel ends the code; while devices are connected or can come
/// back, a small mark at the window's right edge leads back to it. Main thread only.
class Devices {
public:
	/// Listens for the chord.
	/// @param application The application; outlives this.
	/// @param window The app's window; outlives this.
	/// @param panel The panel's screen file (hostScreenFile(), "devices").
	/// @param link How it reaches the network and the app.
	/// @param app The app's name.
	Devices(affresco::Application& application, affresco::Window& window, std::filesystem::path panel,
	        DeviceShareLink link, std::string app);
	/// Stops sharing and closes the panel.
	~Devices();
	Devices(const Devices&) = delete;            ///< It owns a window.
	Devices& operator=(const Devices&) = delete; ///< It owns a window.

	/// Opens the panel with a new code, or brings the one open to the front. Only the person's own press may lead here.
	void open();
	/// Offers where a part the person just cut out goes: this computer, where it is already, or a device connected now.
	/// Nothing to choose, and nothing shown, while none is. Only the person's own press may lead here.
	/// @param part The part.
	/// @param name What the person calls it.
	/// @param area Where it was in the app's window, for the choice to show by it.
	/// @param sent Runs once a device was asked to show it: the window it was cut out into goes. Not after this went.
	void offerPart(affresco::format::PortalSpec part, std::string name, const affresco::Rect& area,
	               std::function<void()> sent);
#ifdef AFFRESCOUI_TEST_DEVICES
	/// Opens the panel and says on the terminal the address of its code, and of each after it: a code used is followed
	/// by another. Only for a hidden test run, reachable from this computer alone.
	void openForTest();
#endif
	/// The panel's screen while it is open; for tests.
	/// @return It, or nullptr.
	[[nodiscard]] affresco::Screen* panel() const noexcept;
	/// What is shared; for tests.
	[[nodiscard]] const DeviceShare& share() const noexcept;

private:
	struct State;
	std::shared_ptr<State> state_; ///< What it holds; the callbacks it leaves hold it weakly.
};

} // namespace host
