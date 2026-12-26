/// @file
/// The host's "Open on your phone" (apps/host/Devices.hpp) over an app's window: the person's chord opens the panel and
/// nothing else does, closing it ends the code and frees its window while devices stay, and the mark over the app leads
/// back to it.

#include "../../../apps/host/Devices.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace {

/// An app that binds nothing, or the panel's chord.
/// @param bound Whether it binds the chord.
/// @return Its document.
std::string appScreen(bool bound) {
	return std::string(R"({"format": "affrescoui-screen", "version": 2, "window": {"width": 400, "height": 300},)") +
	       (bound ? R"("keys": {"mod+shift+y": {"set": "state.pressed", "to": true}}, "state": {"pressed": false},)"
	              : "") +
	       R"("root": {"id": "root"}})";
}

/// What a fake link was asked.
struct Asked {
	bool listening = false;                           ///< Whether it was started and not stopped.
	bool live = false;                                ///< Whether the code can be used.
	std::function<void(host::DeviceArrival)> arrived; ///< Tells of a device that came.
};

/// A link that only keeps what it is asked.
/// @param asked Where.
/// @return It.
host::DeviceShareLink linkOf(Asked& asked) {
	host::DeviceShareLink link;
	link.start = [&asked](std::function<void(host::DeviceArrival)> arrived, const std::function<void(std::string)>&) {
		asked.listening = true;
		asked.arrived = std::move(arrived);
		return host::ShareProblem::None;
	};
	link.newCode = [&asked] {
		asked.live = true;
		return std::string("http://192.168.1.4:7000/device.html#code");
	};
	link.endCode = [&asked] { asked.live = false; };
	link.codeLive = [&asked] { return asked.live; };
	link.forget = [](const std::string&) {};
	link.stop = [&asked] { asked.listening = asked.live = false; };
	link.now = [] { return std::chrono::steady_clock::now(); };
	return link;
}

/// Presses the panel's chord.
/// @param window The app's window.
void pressChord(affresco::Window& window) {
	affresco::KeyEvent press;
	press.key = affresco::Key::Y;
	press.action = affresco::Action::Press;
#ifdef __APPLE__
	press.mods.bits = 0x0008 | 0x0001; // Super and Shift
#else
	press.mods.bits = 0x0002 | 0x0001; // Control and Shift
#endif
	window.routeKey(press);
	press.action = affresco::Action::Release;
	window.routeKey(press);
}

/// Runs the loop for a while.
/// @param app The application.
/// @param window A window that stays open.
void turn(affresco::Application& app, affresco::Window& window) {
	window.setTimer(60, [&app] { app.quit(); });
	app.run();
}

/// The panel's screen file.
/// @return Its path.
std::filesystem::path panelFile() {
	return std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "shared" / "host" / "devices.screen.json";
}

} // namespace

TEST_CASE("devices panel: the chord opens it, closing it ends the code, and the mark leads back") {
	affresco::Application app({nullptr, true}); // hidden windows
	affresco::Screen screen = affresco::Screen::fromString(appScreen(false));
	affresco::Window& window = screen.createWindow(app);
	Asked asked;
	const host::Devices devices(app, window, panelFile(), linkOf(asked), "Flow");
	turn(app, window);
	CHECK_FALSE(asked.listening); // nothing before the person asks
	CHECK(devices.panel() == nullptr);
	CHECK(window.areaMark() == nullptr);

	pressChord(window);
	REQUIRE(devices.panel() != nullptr);
	CHECK(asked.live);
	turn(app, window);
	CHECK(devices.panel()->find("devicesCode") != nullptr);

	asked.live = false;
	asked.arrived({"a", "iPhone"});
	turn(app, window);
	CHECK(devices.panel()->find("devicesDevice") != nullptr);
	REQUIRE(window.areaMark() != nullptr);

	// Escape in the panel closes it
	affresco::KeyEvent escape;
	escape.key = affresco::Key::Escape;
	escape.action = affresco::Action::Press;
	affresco::Window* panel = devices.panel()->find("devicesClose")->window();
	REQUIRE(panel != nullptr);
	panel->routeKey(escape);
	turn(app, window);
	CHECK(devices.panel() == nullptr);
	CHECK(asked.listening); // for the phone, which is connected
	CHECK_FALSE(asked.live);

	const affresco::Rect mark = window.areaMark()->frame();
	const affresco::Vec2 at{(mark.left + mark.right) / 2.0f, (mark.top + mark.bottom) / 2.0f};
	window.routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, {}, at});
	window.routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, {}, at});
	CHECK(devices.panel() != nullptr);
}

TEST_CASE("devices panel: closed with nobody connected, or with the app, nothing listens") {
	affresco::Application app({nullptr, true}); // hidden windows
	affresco::Screen screen = affresco::Screen::fromString(appScreen(false));
	affresco::Window& window = screen.createWindow(app);
	Asked asked;
	auto devices = std::make_unique<host::Devices>(app, window, panelFile(), linkOf(asked), "Flow");
	devices->open();
	devices->panel()->find("devicesClose")->window()->setShouldClose(true); // the window's own close button
	turn(app, window);
	CHECK_FALSE(asked.listening);

	devices->open();
	asked.arrived({"a", "iPhone"});
	devices.reset();
	CHECK_FALSE(asked.listening);
	turn(app, window); // what it had posted finds it gone
	CHECK(window.areaMark() == nullptr);
}

TEST_CASE("devices panel: an app that binds the chord keeps it") {
	affresco::Application app({nullptr, true}); // hidden windows
	affresco::Screen screen = affresco::Screen::fromString(appScreen(true));
	affresco::Window& window = screen.createWindow(app);
	Asked asked;
	const host::Devices devices(app, window, panelFile(), linkOf(asked), "Flow");
	pressChord(window);
	CHECK(devices.panel() == nullptr);
	CHECK(screen.stateJson().find("true") != std::string::npos);
	CHECK_FALSE(asked.listening);
}
