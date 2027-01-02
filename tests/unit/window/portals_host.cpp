/// @file
/// The host's portals (apps/ui/launcher/Portals): the part a cut takes, Cut out and Alt-drag opening a portal over it,
/// a part whose press is the app's never starting one, portals.json written and read back untrusted, the main window
/// hidden on close while the app keeps running, "Open the app", the last portal ending the app, and the limits.

#include "../../../apps/ui/launcher/Portals.hpp"
#include "../../../apps/ui/launcher/Sculpt.hpp"
#include "window/Toolboxing.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

using affresco::Action;
using affresco::json;
using affresco::Key;
using affresco::Mods;
using affresco::MouseButton;
using affresco::Panel;
using affresco::Screen;
using affresco::Tool;
using affresco::Vec2;

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// throws, failing the test

namespace {

constexpr int command = affresco::detail::commandModifier; ///< The command modifier's bit.

/// A folder of its own for a test's files, removed when it goes.
struct Folder {
	std::filesystem::path path; ///< The folder.

	/// Makes it, empty.
	/// @param name Its name, under the system's temporary folder.
	explicit Folder(const std::string& name)
	    : path(std::filesystem::temp_directory_path() / ("affrescoui-portals-" + name)) {
		std::filesystem::remove_all(path);
		std::filesystem::create_directories(path);
	}
	/// Removes it.
	~Folder() {
		std::error_code error;
		std::filesystem::remove_all(path, error);
	}
	Folder(const Folder&) = delete;            ///< It owns the folder.
	Folder& operator=(const Folder&) = delete; ///< It owns the folder.
};

/// A player: a transport with no handler, a pad with a click handler, a list of tracks, buttons popping the transport
/// out and in (the portal step), a shelf of nine small parts, and a timer counting ticks.
/// Generated test data only.
constexpr const char* playerScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"window": { "title": "player", "width": 400, "height": 300 },
	"state": { "ticks": 0, "n": 0, "tracks": [{ "id": "a", "title": "A" }, { "id": "b", "title": "B" }] },
	"actions": { "tick": [{ "increment": "state.ticks" }], "add": [{ "increment": "state.n" }],
		"pop": [{ "portal": "#transport" }], "unpop": [{ "portal": "close", "of": "#transport" }] },
	"root": { "id": "root", "every": { "ms": 20, "do": "tick" }, "children": [
	  { "type": "stack", "direction": "column", "width": 200, "height": 200, "children": [
		{ "type": "panel", "id": "transport", "width": 200, "height": 60, "color": "#203040", "children": [
			{ "type": "label", "text": "Now playing", "width": 120, "height": 20 }] },
		{ "type": "panel", "id": "pad", "width": 100, "height": 40, "color": "#402020", "onClick": "add" },
		{ "type": "stack", "direction": "column", "id": "tracks", "width": 200, "height": 60, "children": [
			{ "type": "label", "id": "track", "repeat": { "for": "track", "in": "state.tracks", "key": "id" },
			  "text": "{{track.title}}", "width": 200, "height": 20 }] },
		{ "type": "stack", "direction": "row", "width": 200, "height": 20, "children": [
			{ "type": "panel", "id": "popOut", "width": 40, "height": 20, "onClick": "pop" },
			{ "type": "panel", "id": "popIn", "width": 40, "height": 20, "onClick": "unpop" }] },
		{ "type": "stack", "direction": "row", "width": 200, "height": 20, "children": [
			{ "type": "panel", "id": "s1", "width": 20, "height": 20 },
			{ "type": "panel", "id": "s2", "width": 20, "height": 20 },
			{ "type": "panel", "id": "s3", "width": 20, "height": 20 },
			{ "type": "panel", "id": "s4", "width": 20, "height": 20 },
			{ "type": "panel", "id": "s5", "width": 20, "height": 20 },
			{ "type": "panel", "id": "s6", "width": 20, "height": 20 },
			{ "type": "panel", "id": "s7", "width": 20, "height": 20 },
			{ "type": "panel", "id": "s8", "width": 20, "height": 20 },
			{ "type": "panel", "id": "s9", "width": 20, "height": 20 } ] }
	] }] }
})json";

/// The centre of a panel, in its window.
/// @param panel The panel.
/// @return The point.
Vec2 centre(const Panel& panel) {
	const affresco::Rect bounds = panel.screenBounds();
	return {(bounds.left + bounds.right) / 2.0f, (bounds.top + bounds.bottom) / 2.0f};
}

/// A point inside a panel, near its bottom-right corner (clear of what it holds at its start).
/// @param panel The panel.
/// @return The point.
Vec2 corner(const Panel& panel) {
	const affresco::Rect bounds = panel.screenBounds();
	return {bounds.right - 4.0f, bounds.bottom - 4.0f};
}

/// The player open in a hidden window, with its portals.
struct Player {
	affresco::Application app{{nullptr, true}};           ///< Hidden windows.
	Screen screen = Screen::fromString(playerScreen, {}); ///< The player.
	affresco::Window& main = screen.createWindow(app);    ///< Its window.
	host::PortalCount count{};                            ///< The process's count.
	std::optional<host::Portals> portals{};               ///< Its portals.

	/// Opens it, its portals kept in a file.
	/// @param file The portals file; empty keeps nothing.
	explicit Player(const std::filesystem::path& file = {}) {
		portals.emplace(host::Portals::Link{
		    .application = app, .screen = screen, .main = main, .count = count, .file = file, .name = "Player"});
		main.render();
	}

	/// A panel of the player.
	/// @param id Its id.
	/// @return It; the test stops without it.
	Panel& panel(std::string_view id) {
		Panel* found = main.root().findById(id);
		REQUIRE(found != nullptr);
		return *found;
	}

	/// The part a cut at a panel takes.
	/// @param id The panel's id.
	/// @return It; the test stops without it.
	affresco::format::PortalPart part(std::string_view id) {
		std::optional<affresco::format::PortalPart> found = screen.portalPartAt(&panel(id));
		REQUIRE(found.has_value());
		return *found;
	}

	/// An Alt-press at a point, then a move and the release.
	/// @param at Where.
	/// @param by How far the pointer moves before the release.
	void altDrag(Vec2 at, Vec2 by) {
		main.routeMouseMove(at);
		main.routeMouseButton({MouseButton::Left, Action::Press, Mods{0x0004}, at});
		main.routeMouseMove({at.x + by.x, at.y + by.y});
		main.routeMouseButton({MouseButton::Left, Action::Release, Mods{0x0004}, {at.x + by.x, at.y + by.y}});
	}

	/// Presses and lets go of a key.
	/// @param key The key.
	/// @param mods The modifiers.
	void type(affresco::Key key, int mods) {
		main.routeKey({key, 0, Action::Press, Mods{mods}});
		main.routeKey({key, 0, Action::Release, Mods{mods}});
	}

	/// A click of the person's at a point.
	/// @param at Where.
	void click(Vec2 at) {
		main.routeMouseMove(at);
		main.routeMouseButton({MouseButton::Left, Action::Press, Mods{}, at});
		main.routeMouseButton({MouseButton::Left, Action::Release, Mods{}, at});
	}

	/// Runs the application a moment, for what was posted (a portal closed from its own press).
	void settle() {
		main.setTimer(40, [this] { app.quit(); });
		app.run();
	}

	/// A state value of the player.
	/// @param key Its key.
	/// @return It.
	[[nodiscard]] json state(const std::string& key) const { return json::parse(screen.stateJson())[key]; }
};

} // namespace

TEST_CASE("portals host: a part is an #id or a program address, its item null, a number or a short text") {
	using affresco::format::PortalSpec;
	CHECK(host::validPortalSpec(PortalSpec{.address = "#transport"}));
	CHECK(host::validPortalSpec(PortalSpec{.address = "#track", .item = "a"}));
	CHECK(host::validPortalSpec(PortalSpec{.address = "#track", .item = 42}));
	CHECK(host::validPortalSpec(PortalSpec{.address = "/program/app.lisp/player"}));
	CHECK_FALSE(host::validPortalSpec(PortalSpec{.address = "/root/children/0"}));
	CHECK_FALSE(
	    host::validPortalSpec(PortalSpec{.address = "/program/" + std::string(host::maxPortalAddressBytes, 'a')}));
	CHECK_FALSE(host::validPortalSpec(PortalSpec{.address = "transport"}));
	CHECK_FALSE(host::validPortalSpec(PortalSpec{.address = "#"}));
	CHECK_FALSE(host::validPortalSpec(PortalSpec{.address = "#" + std::string(host::maxPortalAddressBytes, 'a')}));
	CHECK_FALSE(host::validPortalSpec(PortalSpec{.address = "#track", .item = json::object()}));
	CHECK_FALSE(
	    host::validPortalSpec(PortalSpec{.address = "#track", .item = std::string(host::maxPortalItemBytes + 1, 'a')}));
}

TEST_CASE("portals host: a portal is at least 48 by 32 units, and at most 80% of the display") {
	CHECK(host::portalSize({200.0f, 60.0f}, {1000.0f, 800.0f}) == Vec2{200.0f, 60.0f});
	CHECK(host::portalSize({10.0f, 5.0f}, {1000.0f, 800.0f}) == Vec2{48.0f, 32.0f});
	CHECK(host::portalSize({2000.0f, 2000.0f}, {1000.0f, 800.0f}) == Vec2{800.0f, 640.0f});
	CHECK(host::portalSize({1e30f, -5.0f}, {1000.0f, 800.0f}) == Vec2{800.0f, 32.0f});
}

TEST_CASE("portals host: portals.json is written for the person, read back untrusted, and removed with none") {
	const Folder folder("file");
	const std::filesystem::path file = folder.path / "portals.json";
	const std::vector<host::PortalPlace> places{
	    {.spec = {.address = "#transport"}, .position = {10.0f, 20.0f}, .size = {200.0f, 60.0f}, .pinned = true},
	    {.spec = {.address = "#track", .item = "b"},
		 .position = {30.0f, 40.0f},
		 .size = {200.0f, 20.0f},
		 .pinned = false}};
	REQUIRE(host::savePortals(file, places));
	const std::vector<host::PortalPlace> read = host::loadPortals(file);
	REQUIRE(read.size() == 2);
	CHECK(read[0].spec.address == "#transport");
	CHECK(read[0].spec.item.is_null());
	CHECK(read[0].position == Vec2{10.0f, 20.0f});
	CHECK(read[0].size == Vec2{200.0f, 60.0f});
	CHECK(read[0].pinned);
	CHECK(read[1].spec.item == "b");
	CHECK_FALSE(read[1].pinned);

	// What isn't a place is skipped, and no more than an app's limit are read
	json list = json::array({{{"address", "nothing"}, {"position", {0, 0}}, {"size", {50, 50}}},
	                         {{"address", "#transport"}, {"position", {0}}, {"size", {50, 50}}},
	                         {{"address", "#transport"}, {"position", {0, 0}}, {"size", {"a", 1}}}});
	for(int i = 0; i < 12; ++i) list.push_back({{"address", "#transport"}, {"position", {i, i}}, {"size", {50, 50}}});
	std::ofstream(file, std::ios::binary | std::ios::trunc) << json{{"version", 1}, {"portals", list}}.dump();
	const std::vector<host::PortalPlace> kept = host::loadPortals(file);
	REQUIRE(kept.size() == host::maxPortalsPerApp);
	CHECK(kept[0].position == Vec2{0.0f, 0.0f});

	std::ofstream(file, std::ios::binary | std::ios::trunc) << std::string(host::maxPortalsFileBytes + 1, ' ');
	CHECK(host::loadPortals(file).empty()); // too large: refused whole
	std::ofstream(file, std::ios::binary | std::ios::trunc) << "not json";
	CHECK(host::loadPortals(file).empty());

	REQUIRE(host::savePortals(file, {}));
	CHECK_FALSE(std::filesystem::exists(file));
}

TEST_CASE(
    "portals host: a cut takes the nearest part with an #id, a row with its item, and knows a press is the app's") {
	Player player;
	Panel& transport = player.panel("transport");
	const std::optional<affresco::format::PortalPart> label =
	    player.screen.portalPartAt(player.main.panelAt(centre(transport)));
	REQUIRE(label.has_value()); // the label has no id: its part is the transport
	CHECK(label->panel == &transport);
	CHECK(label->spec.address == "#transport");
	CHECK(label->spec.item.is_null());
	CHECK(label->spec.frame == Vec2{200.0f, 60.0f});
	CHECK_FALSE(label->takesPress);

	CHECK(player.part("pad").takesPress); // its onClick

	const affresco::Rect tracks = player.panel("tracks").screenBounds();
	Panel* row = player.main.panelAt({tracks.left + 10.0f, tracks.top + 10.0f}); // the first track
	REQUIRE(row != nullptr);
	const std::optional<affresco::format::PortalPart> track = player.screen.portalPartAt(row);
	REQUIRE(track.has_value());
	CHECK(track->spec.address == "#track");
	CHECK(track->spec.item.is_string());
	CHECK_FALSE(player.screen.portalPartAt(nullptr).has_value());
}

TEST_CASE("portals host: Sculpt offers Cut out on its bar with the app's portals, and only then") {
	Player player;
	const Vec2 at = corner(player.panel("transport"));
	{
		const host::Sculpt sculpt(player.screen, player.main);
		player.main.setTool(Tool::Sculpt);
		player.main.routeMouseMove(at);
		player.type(Key::Enter, command); // nothing to cut out into: the note says so
		CHECK(player.portals->places().empty());
		player.main.setTool(Tool::Use);
	}
	const host::Sculpt sculpt(player.screen, player.main, &*player.portals);
	player.main.setTool(Tool::Sculpt);
	player.main.routeMouseMove(at);
	CHECK(player.main.sculptedPart() == &player.panel("transport"));
}

TEST_CASE("portals host: an Alt-press on a part whose press is the app's starts no cut") {
	Player player;
	player.altDrag(corner(player.panel("pad")), {}); // a click with Alt held
	CHECK(player.portals->places().empty());
	CHECK(player.count.open == 0);
	CHECK(player.state("n") == 1); // the press was the app's
}

TEST_CASE("portals host: Sculpt's Cut out (Mod+Enter) opens a portal exactly over the part") {
	Player player;
	const host::Sculpt sculpt(player.screen, player.main, &*player.portals);
	player.main.setTool(Tool::Sculpt);
	const Vec2 at = corner(player.panel("transport"));
	player.main.routeMouseMove(at);
	player.type(Key::Enter, command);
	INFO(player.portals->error());
	const std::vector<host::PortalPlace> places = player.portals->places();
	REQUIRE(places.size() == 1);
	CHECK(places[0].spec.address == "#transport");
	CHECK(places[0].size == Vec2{200.0f, 60.0f});
	CHECK(player.count.open == 1);
	CHECK(player.main.tool() == Tool::Sculpt); // the person goes on sculpting
	REQUIRE(player.screen.portals().size() == 1);
	CHECK(player.screen.portals()[0].spec.address == "#transport");
}

TEST_CASE("portals host: Alt-drag on a part with no press of its own opens a portal") {
	Player player;
	player.altDrag(corner(player.panel("transport")), {40.0f, 30.0f});
	INFO(player.portals->error());
	const std::vector<host::PortalPlace> places = player.portals->places();
	REQUIRE(places.size() == 1);
	CHECK(places[0].spec.address == "#transport");
	CHECK(player.state("n") == 0);
}

TEST_CASE("portals host: portals.json is written on open and close, and reopens the portals") {
	const Folder folder("restore");
	const std::filesystem::path file = folder.path / "portals.json";
	{
		Player player(file);
		REQUIRE(player.portals->cut(player.part("transport")));
		CHECK(host::loadPortals(file).size() == 1);
		REQUIRE(player.portals->cut(player.part("pad")));
		CHECK(host::loadPortals(file).size() == 2);
		player.portals->close(player.screen.portals()[1].id);
		CHECK(host::loadPortals(file).size() == 1);
	} // the app goes with its portal open: it is kept
	REQUIRE(host::loadPortals(file).size() == 1);
	Player again(file);
	again.portals->restore();
	INFO(again.portals->error());
	const std::vector<host::PortalPlace> places = again.portals->places();
	REQUIRE(places.size() == 1);
	CHECK(places[0].spec.address == "#transport");
	CHECK(again.count.open == 1);
}

TEST_CASE("portals host: closing the main window hides it while the app runs; Open the app shows it; the last portal "
          "ends the app") {
	Player player;
	REQUIRE(player.portals->cut(player.part("transport")));
	const affresco::format::PortalId id = player.screen.portals().at(0).id;

	CHECK_FALSE(player.main.routeCloseRequest()); // the person closes it: it stays, hidden
	CHECK(player.portals->mainHidden());          // (tests keep every window hidden, so isVisible() tells nothing here)
	CHECK_FALSE(player.main.shouldClose());

	const json before = player.state("ticks");
	player.main.setTimer(200, [&player] { player.app.quit(); });
	player.app.run();
	CHECK(player.state("ticks").get<int>() > before.get<int>()); // its timer kept counting

	player.portals->showMain(); // "Open the app"
	CHECK_FALSE(player.portals->mainHidden());
	CHECK_FALSE(player.main.shouldClose());

	CHECK_FALSE(player.main.routeCloseRequest()); // hidden again
	REQUIRE(player.portals->mainHidden());
	player.portals->close(id);        // the last portal
	CHECK(player.main.shouldClose()); // the app ends as when its window closes
	CHECK(player.count.open == 0);

	player.main.setShouldClose(false);
	CHECK(player.main.routeCloseRequest()); // with no portal, a close closes
}

TEST_CASE("portals host: 8 portals per app and 24 per process; more are refused") {
	{
		Player player;
		for(std::size_t i = 1; i <= host::maxPortalsPerApp; ++i)
			REQUIRE(player.portals->cut(player.part("s" + std::to_string(i))));
		CHECK_FALSE(player.portals->cut(player.part("s9")));
		CHECK_FALSE(player.portals->error().empty());
		CHECK(player.count.open == host::maxPortalsPerApp);
	}
	Player player;
	player.count.open = host::maxPortalsPerProcess; // as if other apps had them
	CHECK_FALSE(player.portals->cut(player.part("transport")));
	CHECK_FALSE(player.portals->error().empty());
	CHECK(player.portals->places().empty());
	player.count.open = 0;
}

TEST_CASE("portals host: a part has one portal: a second cut brings it forward") {
	Player player;
	REQUIRE(player.portals->cut(player.part("transport")));
	REQUIRE(player.portals->cut(player.part("transport")));
	CHECK(player.portals->places().size() == 1);
	CHECK(player.count.open == 1);
}

TEST_CASE("portals host: the app's own portal step opens its part's portal over it, brings it forward, and closes it") {
	Player player;
	player.click(centre(player.panel("popOut")));
	const std::vector<host::PortalPlace> places = player.portals->places();
	REQUIRE(places.size() == 1);
	CHECK(places[0].spec.address == "#transport");
	CHECK(places[0].size == Vec2{200.0f, 60.0f});

	player.click(centre(player.panel("popOut"))); // again: the same portal comes forward
	CHECK(player.portals->places().size() == 1);

	player.click(centre(player.panel("popIn")));
	player.settle();
	CHECK(player.portals->places().empty());
	CHECK(player.count.open == 0);
}

TEST_CASE("portals host: a part's address names it in the form the person sees") {
	// A narrow form repeating the wide one's id for another part, as an app's compact form may. Generated test data.
	affresco::Application app({nullptr, true});
	Screen screen = Screen::fromString(R"json({ "format": "affrescoui-screen", "version": 2,
		"window": { "title": "forms", "width": 400, "height": 300 },
		"root": { "id": "root", "children": [{ "type": "panel", "id": "view", "width": 300, "height": 40 }] },
		"forms": { "compact": { "node": { "id": "root", "children": [
			{ "type": "panel", "id": "view", "width": 120, "height": 30 }] } } } })json",
	                                   {});
	affresco::Window& window = screen.createWindow(app);
	REQUIRE(screen.setForm("compact"));
	window.render();
	Panel* view = window.root().findById("view");
	REQUIRE(view != nullptr);
	const std::optional<affresco::format::PortalPart> part = screen.portalPartAt(view);
	REQUIRE(part.has_value());
	CHECK(part->spec.address == "#view");
	CHECK(part->spec.frame == Vec2{120.0f, 30.0f});
}

// NOLINTEND(bugprone-unchecked-optional-access)
