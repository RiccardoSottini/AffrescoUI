#pragma once

/// @file
/// The host's "Open on your phone": the panel with the code that opens an app on the person's other device, and the
/// devices connected. The panel is a window of the host's own (examples/shared/host/devices.screen.json, or .lisp),
/// opened by the person's own press only, so no document, peer or agent can open, read or draw over it. Nothing listens
/// before it opens for the first time, nor once the person stops sharing or the app closes. How it reaches the network
/// and the running app is in DevicesLink.hpp.

#include <affresco/affresco.hpp>

#include <chrono>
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

/// How DeviceShare reaches the network and the app (deviceShareLink() makes the real one; tests give fakes). Every
/// function runs on the main thread, and so do the two it is given.
struct DeviceShareLink {
	/// Starts listening, and tells of each device that comes or goes until stop. Returns what is in the way.
	std::function<ShareProblem(std::function<void(DeviceArrival)> arrived, std::function<void(std::string)> gone)>
	    start{};
	std::function<std::string()> newCode{};           ///< Makes a code, the one before it useless; empty: no network.
	std::function<void()> endCode{};                  ///< Makes the code useless.
	std::function<bool()> codeLive{};                 ///< Whether the code can still be used.
	std::function<void(const std::string&)> forget{}; ///< Disconnects a device for good, by its id.
	std::function<bool()> canUndo{}; ///< Whether a device wrote records undo would take back; unset: never.
	std::function<void()> undo{};    ///< Takes back what a device did to the app's records last.
	std::function<void()> stop{};    ///< Disconnects every device and stops listening.
	std::function<std::chrono::steady_clock::time_point()> now{}; ///< The time.
	std::chrono::seconds codeLifetime{120};                       ///< How long a code lives.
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
	/// Ends the code, disconnects every device and stops listening.
	void stop();

	/// The devices that came, in order, connected now or able to come back.
	[[nodiscard]] const std::vector<Device>& devices() const noexcept { return devices_; }
	/// Whether something listens.
	[[nodiscard]] bool sharing() const noexcept { return sharing_; }
	/// Whether there is a code that can still be used.
	[[nodiscard]] bool codeLive() const;
	/// What the panel shows.
	/// @return `{"state", "app", "address", "left", "sharing", "undo", "devices": [{"id", "name", "here"}]}`: "undo"
	/// says whether undo() has something to take back, and the state is "code" (with its address and its seconds left),
	/// "used", "expired", "stopped", "noSite", "noNetwork" or "refused".
	[[nodiscard]] affresco::json status() const;

	affresco::Signal<> onChanged; ///< A device came or went, or sharing started or stopped.

private:
	/// Takes a device that came, in place of the one it was.
	/// @param device It.
	void arrived(DeviceArrival device);
	/// Notes that a device's connection closed.
	/// @param id Its id.
	void gone(const std::string& id);
	/// Stops listening, without telling anyone.
	void end();

	DeviceShareLink link_;                       ///< How it reaches the network and the app.
	std::string app_;                            ///< The app's name.
	std::string address_;                        ///< The code's address; empty for none.
	std::chrono::steady_clock::time_point made_; ///< When the code was made.
	std::vector<Device> devices_;                ///< See devices().
	ShareProblem problem_ = ShareProblem::None;  ///< What is in the way.
	bool sharing_ = false;                       ///< See sharing().
	bool used_ = false;                          ///< Whether the last code was used.
	/// Lets a callback of the link know whether this is still there, and still the same sharing.
	std::shared_ptr<bool> alive_;
};

/// Gives the panel's screen what it calls (devices.status, newCode, disconnect, undo, stop and close), each answering
/// with DeviceShare::status(). The panel's screen is the host's own and nobody connects to it, so only the person's
/// presses in it reach them.
/// @param panel The panel's screen, not yet built.
/// @param share What it shows and changes; outlives the screen.
/// @param close Closes the panel.
void giveDeviceCalls(affresco::Screen& panel, DeviceShare& share, std::function<void()> close);

/// The text the mark over the app's window has while devices are connected or can come back: "1 device" or "3 devices",
/// then where a press leads.
/// @param devices How many.
/// @return It.
[[nodiscard]] std::string deviceMarkText(std::size_t devices);

/// The folder of the browser build a phone is given: the one named on the command line, else `device-site` beside the
/// program (a release), else `build-web/site` in the source tree the program was built from (tools/web/build.sh).
/// @param given The folder named (--device-site), which is used or nothing is; empty for none.
/// @param program The folder of the running program.
/// @param source The source tree, or empty in a release.
/// @return The first that holds the page `device.html`; empty if none does.
[[nodiscard]] std::filesystem::path deviceSite(const std::filesystem::path& given, const std::filesystem::path& program,
                                               const std::filesystem::path& source);

/// "Open on your phone" for one app's window. Mod+Shift+Y (Mod being Cmd on macOS and Ctrl elsewhere) opens the panel,
/// from the person's own press only and unless a binding of the app took the chord. Closing the panel ends the code;
/// while devices are connected or can come back, a small mark at the window's right edge leads back to it. Main
/// thread only.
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
