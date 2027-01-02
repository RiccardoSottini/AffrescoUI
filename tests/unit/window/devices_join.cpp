/// @file
/// "Open on another device" and "Join a running app" from end to end, in one process: a home that shares an app
/// (apps/ui/launcher/Devices.hpp over the real network link, on the loopback) and a window that joins it from the link
/// (apps/ui/launcher/Joined.hpp). Every step is the person's press or key in one of the hidden windows.

#include "../../../apps/ui/launcher/Devices.hpp"
#include "../../../apps/ui/launcher/DevicesLink.hpp"
#include "../../../apps/ui/launcher/Join.hpp"
#include "../../../apps/ui/launcher/Joined.hpp"

#include <affresco/affresco.hpp>
#include <affresco/net/DeviceLink.hpp>
#include <affresco/render/Accessibility.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// throws, failing the test

namespace {

using affresco::Panel;
using affresco::Vec2;
using affresco::Window;

/// The app shared: a field, a button that adds a record, and a part to cut out. Generated test data only.
constexpr const char* homeScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"window": { "title": "Notes", "width": 400, "height": 300 },
	"state": { "draft": "", "notes": [] },
	"persist": ["state.notes"],
	"actions": { "add": [{ "push": "state.notes", "value": { "id": "{{'n' + state.notes.length}}" } }] },
	"root": { "id": "root", "children": [{ "type": "column", "id": "main", "width": 300, "height": 200, "children": [
		{ "type": "textarea", "id": "draft", "bind": "state.draft", "height": 30 },
		{ "id": "add", "height": 30, "onClick": "add" },
		{ "type": "column", "id": "player", "height": 60, "color": "#203040", "children": [
			{ "type": "label", "id": "count", "text": "{{state.notes.length}}", "width": 60, "height": 20 }] }
	] }] }
})json";

/// The command modifier's bit.
#ifdef __APPLE__
constexpr int command = 0x0008;
#else
constexpr int command = 0x0002;
#endif

/// The shift modifier's bit.
constexpr int shift = 0x0001;

/// The page a phone would open, in a folder of its own, removed when it goes.
struct Site {
	std::filesystem::path path = std::filesystem::temp_directory_path() / "affrescoui-devices-join"; ///< The folder.

	/// Writes the page.
	Site() {
		std::filesystem::create_directories(path);
		std::ofstream(path / "device.html", std::ios::binary)
		    << R"(<!doctype html><body data-files="{&quot;app.js&quot;:[&quot;app.js&quot;,6]}">page)";
		std::ofstream(path / "app.js", std::ios::binary) << "script";
	}
	/// Removes the folder.
	~Site() {
		std::error_code error;
		std::filesystem::remove_all(path, error);
	}
	Site(const Site&) = delete;            ///< It owns the folder.
	Site& operator=(const Site&) = delete; ///< It owns the folder.
};

/// Presses and lets go of a key.
/// @param window The window.
/// @param key The key.
/// @param mods The modifiers.
void press(Window& window, affresco::Key key, int mods = 0) {
	window.routeKey({key, 0, affresco::Action::Press, affresco::Mods{mods}});
	window.routeKey({key, 0, affresco::Action::Release, affresco::Mods{mods}});
}

/// Clicks a panel at its centre.
/// @param panel The panel, laid out.
void click(Panel& panel) {
	const affresco::Rect at = panel.screenBounds();
	const Vec2 centre{(at.left + at.right) / 2.0f, (at.top + at.bottom) / 2.0f};
	Window& window = *panel.window();
	window.routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, {}, centre});
	window.routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, {}, centre});
}

/// Chooses an option of the choice open in a window.
/// @param window The window.
/// @param index Which, from 0.
void choose(Window& window, std::size_t index) {
	REQUIRE(window.choosing());
	window.render();
	const std::vector<Panel*> options = affresco::findByRole(*window.chooser(), "option");
	REQUIRE(index < options.size());
	click(*options[index]);
}

/// What the mark over a window says: its text, or the name an icon alone has.
/// @param window The window.
/// @return It; empty without a mark.
std::string markOf(const Window& window) {
	const Panel* const mark = window.areaMark();
	if(mark == nullptr) return {};
	const auto* const label = dynamic_cast<const affresco::Label*>(mark);
	return label != nullptr && !label->text().empty() ? label->text() : mark->accessibleLabel();
}

/// Both ends: the home with its app and its panel, and what joined it.
struct Ends {
	affresco::Application app{{nullptr, true}};                       ///< Hidden windows.
	Site site;                                                        ///< The page a phone would open.
	affresco::Screen home = affresco::Screen::fromString(homeScreen); ///< The app.
	Window& main = home.createWindow(app);                            ///< Its window.
	std::optional<host::Devices> devices{};                           ///< Its other devices.
	std::unique_ptr<host::Joined> joined{};                           ///< The other computer's window.
	Window* latest = nullptr;                                         ///< The window opened last.

	/// Opens the home; nothing is shared yet.
	Ends() {
		devices.emplace(app, main, screenFile("devices"), host::deviceShareLink(app, home, site.path, true), "Notes");
		app.onWindowOpened.connect([this](Window& window) { latest = &window; });
		app.onWindowClosed.connect([this](const Window& window) {
			if(joined && joined->closed(window)) joined.reset();
		});
		main.render();
	}

	/// A screen file of the host's own.
	/// @param name Its name.
	/// @return It.
	static std::filesystem::path screenFile(const std::string& name) {
		return std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "shared" / "host" / (name + ".screen.json");
	}

	/// Runs the loop until something holds.
	/// @param holds What.
	/// @return Whether it did within the time given, which a busy machine doesn't reach.
	bool until(const std::function<bool()>& holds) {
		const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
		while(!holds()) {
			if(std::chrono::steady_clock::now() > end) return false;
			main.setTimer(10, [this] { app.quit(); });
			app.run();
		}
		return true;
	}

	/// Opens the panel with the person's chord, and gives the link it shows.
	/// @return It.
	std::string link() {
		press(main, affresco::Key::Y, command | shift);
		REQUIRE(devices->panel() != nullptr);
		return devices->share().status()["address"].get<std::string>();
	}

	/// A panel of the host's panel, laid out.
	/// @param id Its id.
	/// @return It; the test stops without it.
	[[nodiscard]] Panel& inPanel(std::string_view id) const {
		Panel* const found = devices->panel()->find(id);
		REQUIRE_MESSAGE(found != nullptr, std::string(id));
		return *found;
	}

	/// Whether the panel shows something.
	/// @param id Its id.
	/// @return true if it does.
	[[nodiscard]] bool panelHas(std::string_view id) const { return devices->panel()->find(id) != nullptr; }

	/// Joins with a link, and waits until the app shows.
	/// @param with The link.
	/// @return The app's window.
	Window& join(const std::string& with) {
		joined = std::make_unique<host::Joined>(app, screenFile("join"), std::filesystem::path(), with);
		REQUIRE(until([this] { return latest->root().findById("draft") != nullptr && !joined->waiting(); }));
		REQUIRE(until([this] { return here(); }));
		return *latest;
	}

	/// Whether the first device is connected.
	/// @return true if it is.
	[[nodiscard]] bool here() const {
		const auto& all = devices->share().devices();
		return !all.empty() && all.front().here;
	}

	/// The part the first device shows alone, as the panel reads it.
	/// @return Its name; empty for the whole app.
	[[nodiscard]] std::string part() const {
		return devices->share().status()["devices"][0]["part"].get<std::string>();
	}
};

/// The text of a field.
/// @param window Its window.
/// @param id The field.
/// @return It.
std::string textOf(Window& window, std::string_view id) {
	auto* const field = dynamic_cast<affresco::TextArea*>(window.root().findById(id));
	REQUIRE(field != nullptr);
	return field->text();
}

/// Types in a field, as the person.
/// @param window Its window.
/// @param id The field.
/// @param text The text, plain letters.
void type(Window& window, std::string_view id, std::string_view text) {
	window.setFocus(window.root().findById(id));
	for(const char letter : text) window.routeChar({static_cast<char32_t>(letter)});
}

} // namespace

TEST_CASE("join from end to end: the app opens from its link, and what is under way goes on at either end") {
	Ends ends;
	const std::string link = ends.link();
	REQUIRE(link.starts_with("http://127.0.0.1:"));
	Window& there = ends.join(link);
	CHECK(there.title().starts_with("Notes ("));
	CHECK_FALSE(markOf(there).empty());
	for(const affresco::Tool tool : {affresco::Tool::Ask, affresco::Tool::Sculpt, affresco::Tool::Draw})
		CHECK_FALSE(there.toolOffered(tool)); // it does what a device may, no more

	// A change here reaches the home
	click(*there.root().findById("add"));
	REQUIRE(ends.until([&] { return ends.home.stateJson().contains("n0"); }));

	// Going on there: the home's text, in the same field, which has the focus
	type(ends.main, "draft", "from the home");
	REQUIRE(ends.until([&] { return ends.panelHas("devicesContinue"); }));
	click(ends.inPanel("devicesContinue"));
	CHECK(ends.until([&] { return textOf(there, "draft") == "from the home"; }));
	CHECK(ends.until([&] { return there.focusedPanel() == there.root().findById("draft"); }));

	// Going on here: the other end offers, and nothing changes until the person at the home accepts
	type(there, "draft", " and there");
	const std::string typed = textOf(there, "draft");
	press(there, affresco::Key::Y, command | shift);
	choose(there, 0);
	REQUIRE(ends.until([&] { return ends.devices->share().offering() != nullptr && ends.panelHas("devicesAccept"); }));
	CHECK(textOf(ends.main, "draft") == "from the home");
	click(ends.inPanel("devicesAccept"));
	CHECK(ends.until([&] { return textOf(ends.main, "draft") == typed; }));
	CHECK(ends.devices->share().offering() == nullptr);
}

TEST_CASE("join from end to end: a part goes to the other computer, and comes back from either end") {
	Ends ends;
	Window& there = ends.join(ends.link());
	bool sent = false;
	const auto send = [&] {
		const std::optional<affresco::format::PortalPart> part =
		    ends.home.portalPartAt(ends.main.root().findById("player"));
		REQUIRE(part.has_value());
		sent = false;
		ends.devices->offerPart(part->spec, "Player", part->panel->screenBounds(), [&sent] { sent = true; });
	};

	send();
	choose(ends.main, 0); // this computer: the part stays in its window here
	CHECK_FALSE(ends.main.choosing());
	CHECK_FALSE(sent);
	CHECK(ends.part().empty());

	send();
	choose(ends.main, 1);
	CHECK(sent);
	REQUIRE(ends.until([&] { return there.alone() != nullptr; }));
	CHECK(there.alone() == there.root().findById("player"));
	REQUIRE(ends.until([&] { return ends.part() == "Player"; }));
	CHECK(markOf(there).ends_with(": Player"));
	REQUIRE(ends.until([&] { return ends.panelHas("devicesBringBack"); }));
	click(ends.inPanel("devicesBringBack"));
	CHECK(ends.until([&] { return there.alone() == nullptr; }));

	send();
	choose(ends.main, 1);
	REQUIRE(ends.until([&] { return there.alone() != nullptr; }));
	press(there, affresco::Key::Y, command | shift);
	choose(there, 1); // the whole app
	CHECK(ends.until([&] { return there.alone() == nullptr && ends.part().empty(); }));
}

TEST_CASE("join from end to end: a spent link opens nothing, and leaving or stopping is told at the other end") {
	Ends ends;
	const std::string link = ends.link();
	Window& there = ends.join(link);

	// The link works once: a second computer is refused, and the first stays
	{
		std::shared_ptr<void> probe;
		host::MirrorPage page;
		page.silent = true;
		page.open = [&](const std::string& url, const std::string& ticket,
		                std::function<void(const std::string&)> onTicket) {
			return affresco::net::openDeviceLink(ends.app, url, ticket, std::move(onTicket));
		};
		page.probe = [&](const std::string& address, std::function<void(bool)> answered) {
			probe = affresco::net::probeDeviceHome(ends.app, address, std::move(answered));
		};
		page.after = [&](double milliseconds, std::function<void()> task) {
			ends.main.setTimer(milliseconds, std::move(task));
		};
		int arrived = 0;
		host::Join second(std::move(page), [&arrived](affresco::Screen&) { ++arrived; }, {});
		second.start(link);
		CHECK(second.state() == host::JoinState::Connecting);
		CHECK(ends.until([&] { return second.state() == host::JoinState::Expired; }));
		CHECK(arrived == 0);
		CHECK(ends.devices->share().devices().size() == 1U);
		CHECK(ends.here());
	}

	SUBCASE("the person leaves: the home has one device fewer connected") {
		there.setShouldClose(true);
		CHECK(ends.until([&] { return ends.joined == nullptr && !ends.here(); }));
	}
	SUBCASE("the home stops sharing: the app stays to read, and says the connection is gone") {
		const std::string connected = markOf(there);
		click(ends.inPanel("devicesStop"));
		CHECK_FALSE(ends.devices->share().sharing());
		CHECK(ends.until([&] { return markOf(there) != connected; }));
		CHECK(ends.joined != nullptr);
		CHECK(textOf(there, "draft").empty());
	}
	SUBCASE("the home closes") {
		const std::string connected = markOf(there);
		ends.devices.reset();
		CHECK(ends.until([&] { return markOf(there) != connected; }));
	}
}

// NOLINTEND(bugprone-unchecked-optional-access)
