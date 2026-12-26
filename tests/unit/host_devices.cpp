/// @file
/// "Open on your phone" (apps/host/Devices.hpp) without a window of its own or a network: what is shared while the
/// panel opens and closes, devices come and go and a code is used or runs out, on a link that is a fake; and the
/// panel's screen, in both notations, showing it and acting on it.

#include "../../apps/host/Devices.hpp"
#include "../../apps/host/HostScreens.hpp"
#include "Headless.hpp"
#include "Helpers.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using host::DeviceShare;
using host::DeviceShareLink;
using host::ShareProblem;

namespace {

/// A link that keeps what is asked of it.
struct FakeLink {
	ShareProblem problem = ShareProblem::None;        ///< What start says.
	bool network = true;                              ///< Whether there is an address for a code.
	bool listening = false;                           ///< Whether it was started and not stopped.
	bool live = false;                                ///< Whether the code can be used.
	int codes = 0;                                    ///< How many codes it made.
	int theirs = 0;                                   ///< The changes a device made to the records.
	std::vector<std::string> forgotten;               ///< The devices disconnected for good.
	std::chrono::steady_clock::time_point time{};     ///< The time.
	std::function<void(host::DeviceArrival)> arrived; ///< Tells of a device that came.
	std::function<void(std::string)> gone;            ///< Tells of one whose connection closed.

	/// The link.
	/// @return It.
	DeviceShareLink link() {
		DeviceShareLink link;
		link.start = [this](std::function<void(host::DeviceArrival)> came, std::function<void(std::string)> went) {
			if(problem != ShareProblem::None) return problem;
			listening = true;
			arrived = std::move(came);
			gone = std::move(went);
			return ShareProblem::None;
		};
		link.newCode = [this] {
			live = network;
			return network ? "http://192.168.1.4:7000/device.html#code" + std::to_string(++codes) : std::string();
		};
		link.endCode = [this] { live = false; };
		link.codeLive = [this] { return live; };
		link.forget = [this](const std::string& id) { forgotten.push_back(id); };
		link.canUndo = [this] { return theirs > 0; };
		link.undo = [this] { --theirs; };
		link.stop = [this] { listening = live = false; };
		link.now = [this] { return time; };
		return link;
	}

	/// A device comes with the code.
	/// @param id Its id.
	/// @param name Its name.
	void scan(const std::string& id, const std::string& name) {
		live = false;
		arrived({id, name});
	}
};

/// The state the panel shows.
/// @param share What is shared.
/// @return It.
std::string stateOf(const DeviceShare& share) { return share.status()["state"].get<std::string>(); }

/// The first panel with an id, in a subtree.
/// @param screen The screen.
/// @param id The id.
/// @return It; the test fails without it.
affresco::Panel& panelOf(affresco::Screen& screen, const std::string& id) {
	affresco::Panel* panel = screen.find(id);
	REQUIRE_MESSAGE(panel != nullptr, id);
	return *panel;
}

/// Left-clicks at the middle of a panel.
/// @param window The window.
/// @param panel The panel.
void click(affresco::Window& window, const affresco::Panel& panel) {
	const affresco::Rect& bounds = panel.bounds();
	const affresco::Vec2 at{(bounds.left + bounds.right) / 2.0f, (bounds.top + bounds.bottom) / 2.0f};
	window.routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, {}, at});
	window.routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, {}, at});
	window.render();
}

/// Presses and releases a key.
/// @param window The window.
/// @param key The key.
void press(affresco::Window& window, affresco::Key key) {
	affresco::KeyEvent event;
	event.key = key;
	event.action = affresco::Action::Press;
	window.routeKey(event);
	event.action = affresco::Action::Release;
	window.routeKey(event);
}

/// The text a label with an id shows.
/// @param screen The screen.
/// @param id The id.
/// @return It.
std::string textOf(affresco::Screen& screen, const std::string& id) {
	const auto* label = dynamic_cast<const affresco::Label*>(&panelOf(screen, id));
	REQUIRE(label != nullptr);
	return label->text();
}

} // namespace

TEST_CASE("devices: nothing listens before the panel opens, nor once it closes with no device") {
	FakeLink fake;
	DeviceShare share(fake.link(), "Flow");
	CHECK_FALSE(fake.listening);
	CHECK(stateOf(share) == "stopped");
	share.close(); // nothing to close
	CHECK_FALSE(fake.listening);

	share.open();
	CHECK(fake.listening);
	CHECK(share.codeLive());
	const json shown = share.status();
	CHECK(shown["state"] == "code");
	CHECK(shown["app"] == "Flow");
	CHECK(shown["address"] == "http://192.168.1.4:7000/device.html#code1");
	CHECK(shown["left"] == 120);
	CHECK(shown["sharing"] == true);
	share.close();
	CHECK_FALSE(fake.listening);
	CHECK_FALSE(share.sharing());
	CHECK(share.status()["address"] == "");
}

TEST_CASE("devices: a code counts down, runs out, and a new one takes its place") {
	FakeLink fake;
	DeviceShare share(fake.link(), "Flow");
	share.open();
	fake.time += std::chrono::seconds(75);
	CHECK(share.status()["left"] == 45);
	fake.time += std::chrono::seconds(60);
	CHECK(share.status()["left"] == 0); // never below
	fake.live = false;
	CHECK(stateOf(share) == "expired");
	CHECK(share.status()["address"] == ""); // a dead code is not shown
	share.open();
	CHECK(share.status()["address"] == "http://192.168.1.4:7000/device.html#code2");
	CHECK(share.status()["left"] == 120);
}

TEST_CASE("devices: a device stays when the panel closes, and comes back by itself") {
	FakeLink fake;
	DeviceShare share(fake.link(), "Flow");
	int changes = 0;
	share.onChanged.connect([&] { ++changes; });
	share.open();
	fake.scan("a", "iPhone");
	CHECK(stateOf(share) == "used");
	REQUIRE(share.devices().size() == 1);
	CHECK(share.devices()[0].here);
	share.close();
	CHECK(fake.listening); // for its ticket
	CHECK(share.sharing());

	fake.gone("a");
	REQUIRE(share.devices().size() == 1);
	CHECK_FALSE(share.devices()[0].here);
	fake.gone("a"); // told twice
	fake.gone("z"); // never came
	fake.arrived({"a", "iPhone"});
	CHECK(share.devices().size() == 1);
	CHECK(share.devices()[0].here);
	CHECK(changes == 5); // open, came, closed, went, came back
	share.open();
	fake.arrived({"a", "iPhone"}); // back while a code shows: the code is still there
	CHECK(stateOf(share) == "code");
}

TEST_CASE("devices: disconnecting forgets one, and stopping forgets all and ends the server") {
	FakeLink fake;
	DeviceShare share(fake.link(), "Flow");
	share.open();
	fake.scan("a", "iPhone");
	share.open();
	fake.scan("b", "Android phone");
	share.forget("a");
	share.forget("z");
	CHECK(fake.forgotten == std::vector<std::string>{"a"});
	REQUIRE(share.devices().size() == 1);
	CHECK(share.devices()[0].id == "b");
	const auto late = fake.arrived;
	share.stop();
	CHECK_FALSE(fake.listening);
	CHECK(share.devices().empty());
	CHECK(stateOf(share) == "stopped");
	late({"c", "Late"}); // a device that came as it stopped
	CHECK(share.devices().empty());
	share.open(); // and it can start again
	CHECK(fake.listening);
	CHECK(stateOf(share) == "code");
}

TEST_CASE("devices: what is in the way is told, and nothing is left listening") {
	const std::vector<std::pair<ShareProblem, std::string>> problems{{ShareProblem::NoSite, "noSite"},
	                                                                 {ShareProblem::Refused, "refused"}};
	for(const auto& [problem, name] : problems) {
		CAPTURE(name);
		FakeLink fake;
		fake.problem = problem;
		DeviceShare share(fake.link(), "Flow");
		share.open();
		CHECK(stateOf(share) == name);
		CHECK_FALSE(share.sharing());
		fake.problem = ShareProblem::None;
		share.open(); // tried again
		CHECK(stateOf(share) == "code");
	}
	FakeLink fake;
	fake.network = false;
	DeviceShare share(fake.link(), "Flow");
	share.open();
	CHECK(stateOf(share) == "noNetwork");
	CHECK_FALSE(fake.listening);
}

TEST_CASE("devices: a device's name is plain text of a bounded length") {
	FakeLink fake;
	DeviceShare share(fake.link(), "Flow");
	share.open();
	fake.arrived({"a", "\x1b[31mBad\nname\x7f"});
	fake.arrived({"b", ""});
	fake.arrived({"c", std::string(63, 'x') + "\u00e9\u00e9"}); // the limit falls inside a character
	CHECK(share.devices()[0].name == "[31mBadname");
	CHECK(share.devices()[1].name == "Device");
	CHECK(share.devices()[2].name == std::string(63, 'x'));
}

TEST_CASE("devices: the browser build is the one named, else beside the program, else the source tree's") {
	namespace fs = std::filesystem;
	const fs::path folder = affresco::test::uniqueTemporaryPath("affrescoui-device-site");
	const auto make = [&](const fs::path& site) {
		fs::create_directories(site);
		std::ofstream(site / "device.html") << "page";
	};
	const fs::path given = folder / "given", program = folder / "bin", source = folder / "source";
	fs::create_directories(given);
	CHECK(host::deviceSite({}, program, source).empty());
	make(source / "build-web" / "site");
	CHECK(host::deviceSite({}, program, source) == source / "build-web" / "site");
	CHECK(host::deviceSite({}, program, {}).empty()); // a release doesn't look there
	make(program / "device-site");
	CHECK(host::deviceSite({}, program, source) == program / "device-site");
	CHECK(host::deviceSite(given, program, source).empty()); // the one named, or none
	make(given);
	CHECK(host::deviceSite(given, program, source) == given);
	fs::remove_all(folder);
}

TEST_CASE("devices: the panel shows the code and the devices, and its buttons act, in both notations") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		const std::filesystem::path file =
		    std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "shared" / "host" / ("devices.screen." + notation);
		FakeLink fake;
		DeviceShare share(fake.link(), "Flow");
		share.open();
		const ManualClock clock;
		const auto window = createHeadlessWindow(420, 760, clock);
		affresco::Screen screen = host::readHostScreen(file);
		screen.setLocale("en");
		int closed = 0;
		host::giveDeviceCalls(screen, share, [&] { ++closed; });
		screen.build(*window);
		window->render();

		CHECK(textOf(screen, "devicesAddress") == "http://192.168.1.4:7000/device.html#code1");
		CHECK(textOf(screen, "devicesMessage") == "Works once, for 2:00 more");
		CHECK(textOf(screen, "devicesAbout").find("your phone's camera: Flow opens") != std::string::npos);
		CHECK(panelOf(screen, "devicesCode").accessibleRole() == "img");
		CHECK(textOf(screen, "devicesNone") == "None yet");

		click(*window, panelOf(screen, "devicesNewCode"));
		CHECK(textOf(screen, "devicesAddress") == "http://192.168.1.4:7000/device.html#code2");

		// The host tells of a device
		fake.scan("a", "iPhone");
		screen.runAction("devices.show", window->root(), json{{"view", share.status()}}.dump());
		window->render();
		CHECK(screen.find("devicesAddress") == nullptr);
		CHECK(textOf(screen, "devicesMessage") == "Connected. Make a new code to add another device.");
		CHECK(textOf(screen, "devicesName") == "iPhone");
		CHECK(textOf(screen, "devicesWhere") == "Connected");
		CHECK(panelOf(screen, "devicesDisconnect").accessibleLabel() == "Disconnect iPhone");
		CHECK(screen.find("devicesUndo") == nullptr);
		fake.theirs = 2; // it changes records, and the person here takes back what it did, one change at a time
		screen.runAction("devices.show", window->root(), json{{"view", share.status()}}.dump());
		window->render();
		CHECK(panelOf(screen, "devicesUndo").accessibleLabel() == "Undo what a device did last");
		click(*window, panelOf(screen, "devicesUndo"));
		CHECK(fake.theirs == 1);
		click(*window, panelOf(screen, "devicesUndo"));
		CHECK(fake.theirs == 0);
		CHECK(screen.find("devicesUndo") == nullptr);
		click(*window, panelOf(screen, "devicesDisconnect"));
		CHECK(fake.forgotten == std::vector<std::string>{"a"});
		CHECK(textOf(screen, "devicesNone") == "None yet");

		click(*window, panelOf(screen, "devicesStop"));
		CHECK_FALSE(fake.listening);
		CHECK(textOf(screen, "devicesMessage") == "Sharing has stopped: nothing listens and no device is connected.");
		CHECK(screen.find("devicesStop") == nullptr);

		// The keyboard alone: Tab to New code, Enter, and Escape closes
		window->setFocus(&panelOf(screen, "devicesNewCode"));
		press(*window, affresco::Key::Enter);
		window->render();
		CHECK(fake.listening);
		press(*window, affresco::Key::Escape);
		CHECK(closed == 1);
	}
}

TEST_CASE("devices: the panel names what is in the way, in the person's language, in both notations") {
	const std::vector<std::pair<ShareProblem, bool>> problems{
	    {ShareProblem::NoSite, true}, {ShareProblem::Refused, true}, {ShareProblem::None, false}};
	for(const std::string notation : {"json", "lisp"})
		for(const std::string language : {"en", "es", "fr"})
			for(const auto& [problem, network] : problems) {
				CAPTURE(notation);
				CAPTURE(language);
				FakeLink fake;
				fake.problem = problem;
				fake.network = network;
				DeviceShare share(fake.link(), "Flow");
				share.open();
				const ManualClock clock;
				const auto window = createHeadlessWindow(420, 640, clock);
				affresco::Screen screen = host::readHostScreen(std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) /
				                                               "shared" / "host" / ("devices.screen." + notation));
				screen.setLocale(language);
				host::giveDeviceCalls(screen, share, [] {});
				screen.build(*window);
				window->render();
				const std::string text = textOf(screen, "devicesMessage");
				CHECK(text.find("devices.") == std::string::npos); // a key without its text
				CHECK(text.size() > 40);
				CHECK(screen.find("devicesCode") == nullptr);
				CHECK(screen.find("devicesNewCode") != nullptr);
			}
}
