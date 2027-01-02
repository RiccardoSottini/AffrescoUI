/// @file
/// "Open on another device" (apps/ui/launcher/Devices.hpp) without a window of its own or a network: what is shared
/// while the panel opens and closes, devices come and go and a code is used or runs out, on a link that is a fake; and
/// the panel's screen, in both notations, showing it and acting on it.

#include "../../apps/ui/launcher/Devices.hpp"
#include "../../apps/ui/launcher/HostScreens.hpp"
#include "Headless.hpp"
#include "Helpers.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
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
	ShareProblem problem = ShareProblem::None;         ///< What start says.
	bool network = true;                               ///< Whether there is an address for a code.
	bool listening = false;                            ///< Whether it was started and not stopped.
	bool live = false;                                 ///< Whether the code can be used.
	int codes = 0;                                     ///< How many codes it made.
	int theirs = 0;                                    ///< The changes a device made to the records.
	std::vector<std::string> forgotten;                ///< The devices disconnected for good.
	std::chrono::steady_clock::time_point time{};      ///< The time.
	std::function<void(host::DeviceArrival)> arrived;  ///< Tells of a device that came.
	std::function<void(std::string)> gone;             ///< Tells of one whose connection closed.
	std::function<void(std::string)> viewed;           ///< Tells of one that shows, or offers, something else.
	std::map<std::string, affresco::DeviceView> views; ///< What each device shows and offers.
	affresco::DeviceAnswer answers = affresco::DeviceAnswer::Sent; ///< What asking a device comes to.
	bool fits = true;                                              ///< Whether what is offered fits the app.
	std::vector<std::string> asked;                                ///< What was asked of the devices.

	/// The link.
	/// @return It.
	DeviceShareLink link() {
		DeviceShareLink link;
		link.start = [this](host::DeviceEvents events) {
			if(problem != ShareProblem::None) return problem;
			listening = true;
			arrived = std::move(events.arrived);
			gone = std::move(events.gone);
			viewed = std::move(events.viewed);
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
		giveActs(link);
		return link;
	}

	/// Gives a link what the person asks of a device.
	/// @param link The link.
	void giveActs(DeviceShareLink& link) {
		link.continueOn = [this](const std::string& id) {
			asked.push_back("continue " + id);
			return answers;
		};
		link.acceptContinue = [this](const std::string& id) {
			asked.push_back("accept " + id);
			views[id].offer.reset();
			return fits;
		};
		link.declineContinue = [this](const std::string& id) {
			asked.push_back("decline " + id);
			views[id].offer.reset();
		};
		link.showPart = [this](const std::string& id, const affresco::format::PortalSpec& part,
		                       const std::string& name) {
			asked.push_back("show " + part.address + " on " + id);
			if(answers == affresco::DeviceAnswer::Sent) views[id].part = name;
			return answers;
		};
		link.showWhole = [this](const std::string& id) {
			asked.push_back("whole " + id);
			views[id].part.reset();
		};
		link.view = [this](const std::string& id) { return views[id]; };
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

/// The panel's screen file.
/// @param notation "json" or "lisp".
/// @return Its path.
std::filesystem::path panelFile(const std::string& notation) {
	return std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "shared" / "host" / ("devices.screen." + notation);
}

/// The panel over what is shared, in English, on a headless window.
struct Opened {
	ManualClock clock;                        ///< The window's clock.
	std::unique_ptr<affresco::Window> window; ///< The window, which outlives the screen.
	affresco::Screen screen;                  ///< The screen.

	/// Opens it.
	/// @param share What it shows.
	/// @param notation "json" or "lisp".
	/// @param width The window's width.
	/// @param height Its height.
	/// @param language Its language.
	Opened(DeviceShare& share, const std::string& notation, int width, int height, const std::string& language = "en")
	    : window(createHeadlessWindow(width, height, clock)), screen(host::readHostScreen(panelFile(notation))) {
		screen.setLocale(language);
		host::giveDeviceCalls(screen, share, [] {});
		screen.build(*window);
		window->render();
	}
	/// Shows what the host pushes.
	/// @param view It (DeviceShare::status()).
	void push(const json& view) {
		screen.runAction("devices.show", window->root(), json{{"view", view}}.dump());
		window->render();
	}
};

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
		CHECK(textOf(screen, "devicesAbout").find("Flow opens there") != std::string::npos);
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
		CHECK(textOf(screen, "devicesWhere") == "Shows the whole app");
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

TEST_CASE("devices: what is asked of a device comes to a word the panel has a sentence for") {
	using affresco::DeviceAnswer;
	FakeLink fake;
	DeviceShare share(fake.link(), "Flow");
	share.open();
	fake.scan("a", "iPhone");
	const auto told = [&] { return share.status()["told"]["what"].get<std::string>(); };
	CHECK(told().empty());
	const std::vector<std::pair<DeviceAnswer, std::string>> answers{
	    {DeviceAnswer::Sent, "continued"},          {DeviceAnswer::NotConnected, "notConnected"},
	    {DeviceAnswer::Unsupported, "unsupported"}, {DeviceAnswer::Busy, "busy"},
	    {DeviceAnswer::Hidden, "hidden"},           {DeviceAnswer::Missing, "missing"}};
	for(const auto& [answer, name] : answers) {
		CAPTURE(name);
		fake.answers = answer;
		share.continueOn("a");
		CHECK(told() == name);
		CHECK(share.status()["told"]["name"] == "iPhone");
	}
	fake.answers = DeviceAnswer::Sent;
	CHECK(share.showPart("a", {.address = "#board"}, "board"));
	CHECK(told() == "shown");
	CHECK(share.status()["devices"][0]["part"] == "board");
	share.bringBack("a");
	CHECK(told().empty());
	CHECK(share.status()["devices"][0]["part"] == "");
	fake.answers = DeviceAnswer::Hidden;
	CHECK_FALSE(share.showPart("a", {.address = "#board"}, "board"));
	CHECK(told() == "hidden");
	share.close();
	CHECK(told().empty()); // read by now
	const std::size_t before = fake.asked.size();
	CHECK_FALSE(share.showPart("z", {.address = "#board"}, "board"));
	CHECK(fake.asked.size() == before); // unknown: nothing is asked
}

TEST_CASE("devices: every outcome has its sentence in every language, in both notations") {
	FakeLink fake;
	DeviceShare share(fake.link(), "Flow");
	share.open();
	const std::vector<std::string> outcomes{"continued",   "taken", "notTaken", "shown",  "notConnected",
	                                        "unsupported", "busy",  "hidden",   "missing"};
	for(const std::string notation : {"json", "lisp"})
		for(const std::string language : {"en", "es", "fr"}) {
			Opened panel(share, notation, 440, 720, language);
			CHECK(panel.screen.find("devicesTold") == nullptr);
			for(const std::string& outcome : outcomes) {
				CAPTURE(notation);
				CAPTURE(language);
				CAPTURE(outcome);
				json view = share.status();
				view["told"] = {{"what", outcome}, {"name", "iPhone"}};
				panel.push(view);
				const std::string text = textOf(panel.screen, "devicesTold");
				CHECK(text.find("devices.") == std::string::npos);
				CHECK(text.size() > 10);
			}
		}
}

TEST_CASE("devices: a device's offer is plain text, bounded, and answered once") {
	FakeLink fake;
	DeviceShare share(fake.link(), "Flow");
	share.open();
	fake.scan("a", "iPhone");
	int changes = 0;
	share.onChanged.connect([&] { ++changes; });
	CHECK(share.offering() == nullptr);
	share.accept("a"); // it offers nothing
	CHECK(fake.asked.empty());

	fake.views["a"].offer =
	    affresco::ContinueOffer{.text = "Dear\n{{state.secret}}" + std::string(400, 'x'), .places = 2};
	fake.viewed("a");
	CHECK(changes == 1);
	REQUIRE(share.offering() != nullptr);
	CHECK(share.offering()->id == "a");
	const json shown = share.status()["devices"][0];
	CHECK(shown["offers"] == true);
	CHECK(shown["text"].get<std::string>().starts_with("Dear{{state.secret}}xxx"));
	CHECK(shown["text"].get<std::string>().size() == host::maxOfferTextBytes);
	CHECK(host::deviceMarkText(share, "en") == "iPhone: go on here with what you were doing?");
	CHECK(host::deviceMarkText(share, "fr-CA") == "iPhone : continuer ici ce que vous faisiez ?");

	fake.gone("a"); // away, it offers nothing
	CHECK(share.offering() == nullptr);
	fake.arrived({"a", "iPhone"});
	fake.fits = false;
	share.accept("a");
	CHECK(share.status()["told"]["what"] == "notTaken");
	CHECK(share.offering() == nullptr);
	fake.views["a"].offer = affresco::ContinueOffer{};
	fake.fits = true;
	share.accept("a");
	CHECK(share.status()["told"]["what"] == "taken");
	fake.views["a"].offer = affresco::ContinueOffer{};
	share.decline("a");
	CHECK(share.status()["told"]["what"] == "");
	CHECK(fake.asked == std::vector<std::string>{"accept a", "accept a", "decline a"});
}

TEST_CASE("devices: the mark counts the devices, and says what couldn't be done, in the person's language") {
	FakeLink fake;
	DeviceShare share(fake.link(), "Flow");
	share.open();
	fake.scan("a", "iPhone");
	CHECK(host::deviceMarkText(share, "en") == "1 device can use this app: open the panel");
	fake.arrived({"b", "Mac"});
	CHECK(host::deviceMarkText(share, "es") == "2 dispositivos pueden usar esta aplicación: abre el panel");
	fake.answers = affresco::DeviceAnswer::Hidden;
	CHECK_FALSE(share.showPart("b", {.address = "#board"}, "board"));
	CHECK(host::deviceMarkText(share, "en") == "Mac: this couldn't be done. Open the panel to see why");
	share.hush();
	CHECK(host::deviceMarkText(share, "de") == "2 devices can use this app: open the panel");
}

TEST_CASE("devices: the panel answers an offer, goes on elsewhere, brings a part back and copies the link") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		FakeLink fake;
		DeviceShare share(fake.link(), "Flow");
		share.open();
		Opened panel(share, notation, 440, 900);
		affresco::Screen& screen = panel.screen;
		affresco::Window& window = *panel.window;
		CHECK(panelOf(screen, "devicesCopy").accessibleLabel() == "Copy link");
		click(window, panelOf(screen, "devicesCopy"));
		CHECK(window.clipboardText() == "http://192.168.1.4:7000/device.html#code1");
		CHECK(panelOf(screen, "devicesCopy").accessibleLabel() == "Link copied");
		click(window, panelOf(screen, "devicesNewCode"));
		CHECK(panelOf(screen, "devicesCopy").accessibleLabel() == "Copy link"); // another link

		fake.scan("a", "iPhone");
		fake.views["a"].offer = affresco::ContinueOffer{.text = "{{state.view.app}}", .places = 1};
		panel.push(share.status());
		CHECK(textOf(screen, "devicesOfferTitle") == "Go on here with what you were doing on iPhone?");
		CHECK(textOf(screen, "devicesOfferText") == "\u201c{{state.view.app}}\u201d"); // never evaluated
		click(window, panelOf(screen, "devicesAccept"));
		CHECK(fake.asked.back() == "accept a");
		CHECK(textOf(screen, "devicesTold") == "You go on here with what you were doing on iPhone.");
		CHECK(screen.find("devicesOffer") == nullptr);

		CHECK(panelOf(screen, "devicesContinue").accessibleLabel() ==
		      "Continue on iPhone with what you are doing here");
		click(window, panelOf(screen, "devicesContinue"));
		CHECK(fake.asked.back() == "continue a");
		CHECK(screen.find("devicesBringBack") == nullptr);
		fake.views["a"].part = "board";
		panel.push(share.status());
		CHECK(textOf(screen, "devicesWhere") == "Shows only board");
		click(window, panelOf(screen, "devicesBringBack"));
		CHECK(fake.asked.back() == "whole a");
		CHECK(textOf(screen, "devicesWhere") == "Shows the whole app");

		fake.views["a"].offer = affresco::ContinueOffer{};
		panel.push(share.status());
		CHECK(screen.find("devicesOfferText") == nullptr);
		window.setFocus(&panelOf(screen, "devicesDecline")); // by the keyboard
		press(window, affresco::Key::Enter);
		CHECK(fake.asked.back() == "decline a");
	}
}

TEST_CASE("devices: Undo is there without scrolling, however many devices there are and however small the panel") {
	FakeLink fake;
	DeviceShare share(fake.link(), "Flow");
	share.open();
	for(int device = 0; device < 8; ++device) fake.arrived({std::to_string(device), "iPhone"});
	fake.theirs = 1;
	Opened panel(share, "json", 340, 440);
	CHECK(panelOf(panel.screen, "devicesUndo").screenBounds().bottom < 440.0f);
	click(*panel.window, panelOf(panel.screen, "devicesUndo"));
	CHECK(fake.theirs == 0);
}

TEST_CASE("devices: only the person's own press asks anything, whatever a step, an action or a timer calls") {
	FakeLink fake;
	DeviceShare share(fake.link(), "Flow");
	share.open();
	fake.scan("a", "iPhone");
	fake.views["a"].offer = affresco::ContinueOffer{};
	fake.theirs = 1;
	json actions = json::object();
	const std::vector<std::string> asks{"newCode",   "continue",   "accept", "decline",
	                                    "bringBack", "disconnect", "undo",   "stop"};
	for(const std::string& ask : asks)
		actions[ask] = json::array({json{{"call", "devices." + ask}, {"with", {{"id", "a"}}}}});
	const json document{{"format", "affrescoui-screen"},
	                    {"version", 2},
	                    {"actions", actions},
	                    {"root", {{"id", "root"}, {"every", {{"ms", 10}, {"do", "stop"}}}}}};
	ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(100, 100, clock);
	affresco::Screen screen = affresco::Screen::fromString(document.dump());
	host::giveDeviceCalls(screen, share, [] {});
	std::string told;
	static_cast<void>(screen.onError([&](const std::string& error) { told += error; }));
	screen.build(*window);
	window->render();
	const std::string refusal = "only the person's own click or key";
	for(const std::string& ask : asks) {
		CAPTURE(ask);
		told.clear();
		screen.runAction(ask, window->root(), "{}");
		CHECK(told.find(refusal) != std::string::npos);
	}
	told.clear();
	clock.advance(50.0); // the timer's
	window->render();
	CHECK(told.find(refusal) != std::string::npos);
	CHECK(fake.asked.empty());
	CHECK(fake.forgotten.empty());
	CHECK(fake.codes == 1);
	CHECK(fake.theirs == 1);
	CHECK(fake.listening);
}
