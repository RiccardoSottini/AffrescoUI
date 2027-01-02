/// @file
/// The host's lens chooser (apps/ui/launcher/Lenses.cpp): the lenses a collection's shape fits and the chips that map
/// its roles, the keys that open it (L, unless a text field has the keys or the document binds L; Mod+Shift+L always),
/// the mark that shows after the pointer rests, and the lenses file, written and read back with its limits.

#include "../../../apps/ui/launcher/Lenses.hpp"
#include "Headless.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using affresco::Action;
using affresco::ChooseResult;
using affresco::json;
using affresco::Key;
using affresco::Mods;
using affresco::Panel;
using affresco::Screen;
using affresco::format::Collection;
using affresco::format::LensChoice;
using affresco::format::ShapeFieldType;

namespace {

#ifdef __APPLE__
constexpr int commandShift = 0x0008 | 0x0001; ///< Super and Shift.
#else
constexpr int commandShift = 0x0002 | 0x0001; ///< Control and Shift.
#endif

/// A collection of tasks: a title, a due date, a creation date, a status, a picture and a note.
/// @param panel The panel that shows it.
/// @return It.
Collection tasks(const Panel* panel = nullptr) {
	Collection collection;
	collection.address = "/root/children/0";
	collection.shape.fields = {{"title", ShapeFieldType::Text, {}, "title"},  {"due", ShapeFieldType::Date, {}, "date"},
	                           {"created", ShapeFieldType::DateTime, {}, ""}, {"state", ShapeFieldType::Enum, {}, ""},
	                           {"photo", ShapeFieldType::Image, {}, "image"}, {"note", ShapeFieldType::Text, {}, ""}};
	collection.shape.roles = {{"title", "title"}, {"date", "due"}, {"status", "state"}, {"image", "photo"}};
	collection.panel = panel;
	return collection;
}

/// Finds the collection a panel is in: the panel with the id "list", or one of its children.
/// @return The finder.
host::Lenses::CollectionAt finder() {
	return [](const Panel& panel) -> std::optional<Collection> {
		for(const Panel* at = &panel; at; at = at->parent())
			if(at->id() == "list") return tasks(at);
		return std::nullopt;
	};
}

/// The centre of a panel, in the window.
/// @param panel The panel.
/// @return Its centre.
affresco::Vec2 centre(const Panel& panel) {
	const affresco::Rect bounds = panel.screenBounds();
	return {(bounds.left + bounds.right) / 2.0f, (bounds.top + bounds.bottom) / 2.0f};
}

/// Presses and lets go of a key.
/// @param window The window.
/// @param key The key.
/// @param mods The modifiers.
void type(affresco::Window& window, Key key, int mods = 0) {
	window.routeKey({key, 0, Action::Press, Mods{mods}});
	window.routeKey({key, 0, Action::Release, Mods{mods}});
}

/// A screen with a list and a text field, its document's keys given.
/// @param keys The document's keys, as JSON.
/// @return The screen.
std::string listScreen(const std::string& keys) {
	return R"json({ "format": "affrescoui-screen", "version": 2, "state": { "text": "", "n": 0 },
		"actions": { "add": [{ "increment": "state.n", "by": 1 }] }, "keys": )json" +
	       keys + R"json(, "window": { "title": "t", "width": 400, "height": 300 },
		"root": { "id": "root", "children": [
			{ "id": "list", "type": "column", "width": 200, "height": 100 },
			{ "id": "field", "type": "textarea", "bind": "state.text", "width": 200, "height": 40 } ] } })json";
}

/// A folder of its own for a test's files, removed when it goes.
struct Folder {
	std::filesystem::path path; ///< The folder.

	/// Makes it, empty.
	/// @param name Its name, under the system's temporary folder.
	explicit Folder(const std::string& name)
	    : path(std::filesystem::temp_directory_path() / ("affrescoui-lenses-" + name)) {
		std::filesystem::remove_all(path);
	}
	/// Removes it.
	~Folder() {
		std::error_code error;
		std::filesystem::remove_all(path, error);
	}
	Folder(const Folder&) = delete;            ///< It owns the folder.
	Folder& operator=(const Folder&) = delete; ///< It owns the folder.
};

/// Writes a file.
/// @param file The file.
/// @param text What it holds.
void write(const std::filesystem::path& file, const std::string& text) {
	std::filesystem::create_directories(file.parent_path());
	std::ofstream(file, std::ios::binary) << text;
}

} // namespace

TEST_CASE("lenses: the app as written first, then each lens the shape fits, with a chip per role they use") {
	const host::LensOffer offer = host::offerFor(tasks(), {});
	REQUIRE(offer.options.options.size() == 5);
	CHECK(offer.options.options[0].label == "Original");
	CHECK(offer.lenses == std::vector<std::string>{"", "lens.table", "lens.board", "lens.calendar", "lens.gallery"});
	CHECK(offer.options.selected == 0);
	CHECK(offer.roles == std::vector<std::string>{"status", "title", "date", "image"});
	REQUIRE(offer.options.chips.size() == 4);
	CHECK(offer.options.chips[0].label == "Status");
	CHECK(offer.options.chips[2].choices == std::vector<std::string>{"due", "created"}); // the shape's own first
	CHECK(offer.options.chips[1].choices == std::vector<std::string>{"title", "note"});

	Collection plain = tasks();
	plain.shape.roles.clear();
	plain.shape.fields.resize(1);
	const host::LensOffer table = host::offerFor(plain, {});
	CHECK(table.lenses == std::vector<std::string>{"", "lens.table"}); // records: a table, and nothing else fits
	CHECK(table.options.chips.empty());
}

TEST_CASE("lenses: with no status, priority, tags or group, a board fits an enum field of a few values") {
	Collection apps;
	apps.address = "/root/children/0";
	apps.shape.fields = {
	    {"name", ShapeFieldType::Text, {}, "title"},
	    {"size", ShapeFieldType::Enum, {"S", "M", "L", "XL", "XXL", "3", "4", "5", "6", "7", "8", "9", "10"}, ""},
	    {"category", ShapeFieldType::Enum, {"Games", "Tools", "Media"}, ""},
	    {"kind", ShapeFieldType::Enum, {"Game", "Tool"}, ""}};
	apps.shape.roles = {{"title", "name"}};
	const host::LensOffer offer = host::offerFor(apps, {});
	CHECK(offer.lenses == std::vector<std::string>{"", "lens.table", "lens.board"});
	REQUIRE(offer.roles == std::vector<std::string>{"status", "title", "image"});
	CHECK(offer.options.chips[0].choices == std::vector<std::string>{"category", "kind"}); // not 13 values, not text
	CHECK(offer.options.chips[0].selected == 0);
	// No image of their own: the cards show none, or the app's own row when the person asks
	CHECK(offer.options.chips[2].choices == std::vector<std::string>{"none", "the app's own row"});
	const LensChoice board = host::choiceOf(offer, ChooseResult{false, 2, {0, 0, 0}});
	CHECK(board.mapping == json{{"status", "category"}}); // the first, by default
	CHECK(host::choiceOf(offer, ChooseResult{false, 2, {1, 0, 0}}).mapping == json{{"status", "kind"}});
	CHECK(host::choiceOf(offer, ChooseResult{false, 2, {0, 0, 1}}).mapping ==
	      json{{"status", "category"}, {"image", "__row"}});

	Collection notes = apps;
	notes.shape.fields = {{"name", ShapeFieldType::Text, {}, "title"}, {"body", ShapeFieldType::Text, {}, ""}};
	CHECK(host::offerFor(notes, {}).lenses == std::vector<std::string>{"", "lens.table"}); // free text only: no board
	notes.shape.fields.push_back({"mood", ShapeFieldType::Enum, {"calm"}, ""});
	CHECK(host::offerFor(notes, {}).lenses == std::vector<std::string>{"", "lens.table"}); // one value: one column
}

TEST_CASE("lenses: the current lens and its mapping are selected, and a choice maps only the roles changed") {
	const std::vector<LensChoice> chosen{{"/root/children/0", "lens.calendar", {{"date", "created"}}}};
	const host::LensOffer offer = host::offerFor(tasks(), chosen);
	CHECK(offer.options.selected == 3);
	CHECK(offer.options.chips[2].selected == 1);

	const LensChoice calendar = host::choiceOf(offer, ChooseResult{false, 3, {1, 1, 1, 0}});
	CHECK(calendar.lens == "lens.calendar");
	CHECK(calendar.mapping.size() == 2); // not the status: a calendar doesn't use it
	CHECK(calendar.mapping["date"] == "created");
	CHECK(calendar.mapping["title"] == "note");
	const LensChoice board = host::choiceOf(offer, ChooseResult{false, 2, {0, 0, 1, 0}});
	CHECK(board.lens == "lens.board");
	CHECK(board.mapping == json::object());                                          // the shape's own
	CHECK(host::choiceOf(offer, ChooseResult{false, 0, {1, 1, 1, 0}}).lens.empty()); // as written again
}

TEST_CASE("lenses: a role the app fills with an expression is offered as the app's own, mapping nothing") {
	Collection collection = tasks();
	collection.shape.roles["title"] = "{{task.title + task.note}}";
	const host::LensOffer offer = host::offerFor(collection, {});
	CHECK(offer.options.chips[1].choices == std::vector<std::string>{"as the app says", "title", "note"});
	CHECK(host::choiceOf(offer, ChooseResult{false, 1, {0, 0, 0, 0}}).mapping == json::object());
	CHECK(host::choiceOf(offer, ChooseResult{false, 2, {0, 1, 0, 0}}).mapping == json{{"title", "title"}});
}

TEST_CASE("lenses: Mod+Shift+L opens the chooser over the list under the pointer; a bare L never does") {
	affresco::Application app({nullptr, true});
	Screen screen = Screen::fromString(listScreen(R"({})"), {});
	affresco::Window& window = screen.createWindow(app);
	const host::Lenses lenses(screen, window, finder(), {}, false);
	window.render();
	Panel* list = window.root().findById("list");
	Panel* field = window.root().findById("field");
	REQUIRE(list != nullptr);
	REQUIRE(field != nullptr);

	window.routeMouseMove(centre(*field)); // no collection there, and nothing focused: nothing
	type(window, Key::L, commandShift);
	CHECK_FALSE(window.choosing());

	window.routeMouseMove(centre(*list));
	type(window, Key::L); // a bare L is a letter, never the chooser's
	CHECK_FALSE(window.choosing());
	type(window, Key::L, commandShift);
	REQUIRE(window.choosing());
	type(window, Key::Escape);
	CHECK_FALSE(window.choosing());

	window.setFocus(field); // typing: L is a letter
	type(window, Key::L);
	CHECK_FALSE(window.choosing());
	type(window, Key::L, commandShift); // the shortcut always opens it
	CHECK(window.choosing());
}

TEST_CASE("lenses: a document's own L is its, and Mod+Shift+L opens over the focused list with none hovered") {
	affresco::Application app({nullptr, true});
	Screen screen = Screen::fromString(listScreen(R"({ "l": "add" })"), {});
	affresco::Window& window = screen.createWindow(app);
	const host::Lenses lenses(screen, window, finder(), {}, false);
	window.render();
	Panel* list = window.root().findById("list");
	REQUIRE(list != nullptr);
	window.routeMouseMove(centre(*list));
	type(window, Key::L);
	CHECK_FALSE(window.choosing());
	CHECK(json::parse(screen.stateJson())["n"] == 1);

	window.routeMouseMove({399.0f, 299.0f}); // over nothing of the list
	window.setFocus(list);
	type(window, Key::L, commandShift);
	CHECK(window.choosing());
}

TEST_CASE("lenses: the app's own key handling wins: an onKey that hears L, a binding of Mod+Shift+L") {
	affresco::Application app({nullptr, true});
	std::string text = listScreen(R"({ "mod+shift+l": "add" })");
	const std::string root = R"("root": { "id": "root",)";
	text.replace(text.find(root), root.size(), root + R"( "onKey": "add",)");
	Screen screen = Screen::fromString(text, {});
	affresco::Window& window = screen.createWindow(app);
	const host::Lenses lenses(screen, window, finder(), {}, false);
	window.render();
	Panel* list = window.root().findById("list");
	REQUIRE(list != nullptr);
	window.routeMouseMove(centre(*list));

	type(window, Key::L, commandShift); // the app binds the chord: it runs, alone
	CHECK_FALSE(window.choosing());
	CHECK(json::parse(screen.stateJson())["n"] == 1);

	window.setFocus(list); // its onKey hears L, which the chooser never takes
	type(window, Key::L);
	CHECK_FALSE(window.choosing());
	CHECK(json::parse(screen.stateJson())["n"] == 2);
}

TEST_CASE("lenses: the mark shows after the pointer rests over a list, goes when it leaves, and opens the chooser") {
	affresco::detail::ManualClock clock;
	const std::unique_ptr<affresco::Window> window = affresco::detail::createHeadlessWindow(400, 300, clock);
	Panel& list = window->root().add<Panel>();
	list.setId("list");
	list.setPosition(affresco::px(20.0f), affresco::px(20.0f));
	list.setSize(affresco::px(200.0f), affresco::px(100.0f));
	Screen screen = Screen::fromString(listScreen(R"({})"), {});
	const host::Lenses lenses(screen, *window, finder(), {}, true);
	window->render();

	window->routeMouseMove({100.0f, 60.0f});
	clock.advance(host::Lenses::markDelayMs - 50.0);
	window->render();
	CHECK(window->areaMark() == nullptr); // not yet
	clock.advance(100.0);
	window->render();
	REQUIRE(window->areaMark() != nullptr);
	const affresco::Vec2 mark = centre(*window->areaMark());
	window->routeMouseButton({affresco::MouseButton::Left, Action::Press, Mods{}, mark});
	window->routeMouseButton({affresco::MouseButton::Left, Action::Release, Mods{}, mark});
	window->render();
	CHECK(window->choosing());
	CHECK(window->areaMark() == nullptr); // the chooser shows instead
	type(*window, Key::Escape);

	window->routeMouseMove({100.0f, 60.0f});
	window->routeMouseMove({101.0f, 61.0f});
	clock.advance(host::Lenses::markDelayMs + 1.0);
	window->render();
	REQUIRE(window->areaMark() != nullptr);
	window->routeMouseMove({300.0f, 250.0f}); // it left the list
	CHECK(window->areaMark() == nullptr);
}

TEST_CASE("lenses: the mark takes only a press on itself, and a scroll, a resize or a key hides it") {
	affresco::detail::ManualClock clock;
	const std::unique_ptr<affresco::Window> window = affresco::detail::createHeadlessWindow(400, 300, clock);
	Panel& list = window->root().add<Panel>();
	list.setId("list");
	list.setPosition(affresco::px(20.0f), affresco::px(20.0f));
	list.setSize(affresco::px(200.0f), affresco::px(100.0f));
	int presses = 0;
	list.onMouseButton.connect(
	    [&](const affresco::MouseButtonEvent& event) { presses += event.action == Action::Press; });
	Screen screen = Screen::fromString(listScreen(R"({})"), {});
	const host::Lenses lenses(screen, *window, finder(), {}, true);
	window->render();
	const auto rest = [&] {
		window->routeMouseMove({100.0f, 60.0f});
		window->routeMouseMove({101.0f, 61.0f});
		clock.advance(host::Lenses::markDelayMs + 1.0);
		window->render();
	};

	rest();
	REQUIRE(window->areaMark() != nullptr);
	const affresco::Rect mark = window->areaMark()->frame();
	const affresco::Vec2 beside{mark.left - 4.0f, mark.top + 2.0f}; // in the list, next to the mark
	window->routeMouseButton({affresco::MouseButton::Left, Action::Press, Mods{}, beside});
	window->routeMouseButton({affresco::MouseButton::Left, Action::Release, Mods{}, beside});
	CHECK(presses == 1); // the app's
	CHECK_FALSE(window->choosing());

	window->routeScroll({{0.0f, -1.0f}, {101.0f, 61.0f}});
	CHECK(window->areaMark() == nullptr);
	rest();
	REQUIRE(window->areaMark() != nullptr);
	window->onResize({500, 400});
	CHECK(window->areaMark() == nullptr);
	rest();
	REQUIRE(window->areaMark() != nullptr);
	type(*window, Key::Down);
	CHECK(window->areaMark() == nullptr);
}

TEST_CASE("lenses: the file is written atomically for the person alone, and read back") {
	const Folder folder("roundtrip");
	const std::filesystem::path file = host::lensesFile(folder.path, "notes", folder.path / "app");
	CHECK(file == Screen::appDataDirectory(folder.path, "notes") / "lenses.json");
	CHECK(host::lensesFile("", "notes", "/x/flow").empty()); // no data folder: nothing kept

	const std::vector<LensChoice> chosen{{"/root/children/0", "lens.board", {{"status", "state"}}},
	                                     {"tasks:3", "lens.table", json::object()}};
	REQUIRE(host::saveLenses(file, {}, chosen));
	for(const auto& entry : std::filesystem::directory_iterator(file.parent_path())) // the file written was renamed
		CHECK_FALSE(entry.path().filename().string().starts_with("lenses.json.new"));
#ifndef _WIN32
	using std::filesystem::perms;
	CHECK((std::filesystem::status(file).permissions() & perms::all) == (perms::owner_read | perms::owner_write));
#endif
	const std::vector<LensChoice> read = host::loadLenses(file).value_or(std::vector<LensChoice>{});
	REQUIRE(read.size() == 2);
	CHECK(read[0].lens == "lens.board");
	CHECK(read[0].mapping == json{{"status", "state"}});
	CHECK(read[1].address == "tasks:3");
	// No file: nothing chosen yet (not refused, which would give the one-entry fallback)
	CHECK(host::loadLenses(folder.path / "none.json").value_or(std::vector<LensChoice>(1)).empty());
}

TEST_CASE("lenses: an app's file is its place's, never another app's of the same id") {
	const Folder folder("bound");
	const std::filesystem::path first = host::lensesFile(folder.path, "notes", folder.path / "one");
	const std::filesystem::path second = host::lensesFile(folder.path, "notes", folder.path / "two");
	REQUIRE_FALSE(first.empty());
	REQUIRE_FALSE(second.empty());
	CHECK(first != second);
	CHECK(second == Screen::appDataDirectory(folder.path, "notes", folder.path / "two") / "lenses.json");
	REQUIRE(host::saveLenses(first, {}, {{"/root/children/0", "lens.board", json::object()}}));
	CHECK(host::loadLenses(second).value_or(std::vector<LensChoice>(1)).empty());
}

TEST_CASE("lenses: a document opened alone keeps its lenses where its grants are, bound to its place") {
	const Folder folder("alone");
	const std::filesystem::path board = folder.path / "x/board.screen.lisp";
	const std::filesystem::path file = host::lensesFile(folder.path, "board", board);
	CHECK(file == Screen::appDataDirectory(folder.path, "board", board) / "lenses.json"); // as host::grantsFile()
	// Another document of the same name elsewhere gets a folder of its own
	CHECK(host::lensesFile(folder.path, "board", folder.path / "y/board.screen.lisp") != file);
}

TEST_CASE("lenses: windows writing the same file each add their own change, never undo another's") {
	const Folder folder("merged");
	const std::filesystem::path file = folder.path / "lenses.json";
	const LensChoice board{"/root/children/0", "lens.board", json::object()};
	const LensChoice table{"/root/children/1", "lens.table", json::object()};
	const LensChoice calendar{"/root/children/0", "lens.calendar", json::object()};
	REQUIRE(host::saveLenses(file, {}, {board})); // one window chooses a board
	REQUIRE(host::saveLenses(file, {}, {table})); // another, opened before, a table elsewhere
	std::vector<LensChoice> read = host::loadLenses(file).value_or(std::vector<LensChoice>{});
	REQUIRE(read.size() == 2);                    // both stay
	REQUIRE(host::saveLenses(file, {table}, {})); // the second clears its table
	read = host::loadLenses(file).value_or(std::vector<LensChoice>{});
	REQUIRE(read.size() == 1);
	CHECK(read[0].lens == "lens.board");                  // the first's board stays
	REQUIRE(host::saveLenses(file, {board}, {calendar})); // the first changes its own
	read = host::loadLenses(file).value_or(std::vector<LensChoice>{});
	REQUIRE(read.size() == 1);
	CHECK(read[0].lens == "lens.calendar");
	REQUIRE(host::saveLenses(file, {}, {table, calendar})); // unchanged choices leave the file's as they are
	CHECK(host::loadLenses(file).value_or(std::vector<LensChoice>{}).size() == 2);
}

TEST_CASE("lenses: a file in the working folder or under a missing root is written or refused, never recursed") {
	const Folder folder("relative");
	std::filesystem::create_directories(folder.path);
	const std::filesystem::path before = std::filesystem::current_path();
	std::filesystem::current_path(folder.path);
	CHECK(host::saveLenses("plain.lenses.json", {}, {})); // no folder: the working one
	CHECK(host::saveLenses("made/here/plain.lenses.json", {}, {}));
	CHECK(std::filesystem::is_regular_file(folder.path / "made/here/plain.lenses.json"));
	std::filesystem::current_path(before);
}

TEST_CASE("lenses: an oversized, malformed or overfull file is refused whole") {
	const Folder folder("refused");
	const std::filesystem::path file = folder.path / "lenses.json";
	const auto entry = [](int index) {
		return json{{"address", "/a/" + std::to_string(index)}, {"lens", "lens.table"}, {"mapping", json::object()}};
	};
	json full = json::array();
	for(int index = 0; index < static_cast<int>(host::maxLensEntries) + 1; ++index) full.push_back(entry(index));
	write(file, json{{"lenses", full}}.dump());
	CHECK_FALSE(host::loadLenses(file).has_value());

	write(file, std::string(host::maxLensFileBytes + 1U, ' ') + R"({"lenses": []})");
	CHECK_FALSE(host::loadLenses(file).has_value());
	for(const char* bad : {"{", "[]", R"({"lenses": {}})", R"({"lenses": [{"address": "/a", "lens": "table"}]})",
	                       R"({"lenses": [{"address": "", "lens": "lens.table"}]})",
	                       R"({"lenses": [{"address": "/a", "lens": "lens.table", "mapping": {"date": 3}}]})"}) {
		CAPTURE(bad);
		write(file, bad);
		CHECK_FALSE(host::loadLenses(file).has_value());
	}
	write(file, json{{"lenses", json::array({entry(1)})}}.dump());
	CHECK(host::loadLenses(file).has_value());
#ifndef _WIN32
	std::filesystem::remove(file);
	std::filesystem::create_symlink(folder.path / "elsewhere.json", file);
	CHECK_FALSE(host::loadLenses(file).has_value()); // a link isn't followed
#endif
}

TEST_CASE("lenses: a choice made after the document changed under the chooser lands on no list") {
	// Lists side by side: a list put in front of them moves each to the next one's address
	const std::string items = R"([{"id": "1", "name": "One", "due": "2026-12-01"},
		{"id": "2", "name": "Two", "due": "2026-12-02"}])";
	const auto column = [](const std::string& id, const std::string& in) {
		return R"({ "id": ")" + id + R"(", "type": "column", "width": 120, "height": 100, "children": [
			{ "repeat": { "for": "item", "in": ")" +
		       in + R"(", "key": "id" }, "type": "label", "text": "{{item.name}}", "height": 20 } ] })";
	};
	affresco::Application app({nullptr, true});
	Screen screen = Screen::fromString(
	    R"({ "format": "affrescoui-screen", "version": 2, "state": { "first": )" + items + R"(, "second": )" + items +
	        R"( }, "window": { "title": "t", "width": 400, "height": 300 },
		"root": { "id": "root", "type": "row", "children": [ )" +
	        column("first", "state.first") + ", " + column("second", "state.second") + " ] } }",
	    {});
	affresco::Window& window = screen.createWindow(app);
	const host::Lenses lenses(
	    screen, window, [&screen](const Panel& panel) { return screen.collectionAt(panel); }, {}, false);
	window.render();
	const Panel* first = window.root().findById("first");
	REQUIRE(first != nullptr);
	REQUIRE(!first->children().empty());

	window.routeMouseMove(centre(*first->children().front()));
	type(window, Key::L, commandShift);
	REQUIRE(window.choosing());
	std::string error;
	REQUIRE(screen.applyRevision(R"({"author": "peer", "message": "a list in front", "patch": [{"op": "add",
		"path": "/root/children/0", "value": )" +
	                                 column("third", "state.second") + "}]}",
	                             &error));
	window.render();
	REQUIRE(window.choosing()); // still open: the lens the person picks is for the list as it was
	type(window, Key::Right);
	type(window, Key::Enter);
	window.render(); // the choice is told once its event is delivered
	CHECK_FALSE(window.choosing());
	CHECK(screen.lenses().empty()); // never the list that now has the address the chooser was opened for

	// Chosen again, over the list as it is now, the same keys give it the lens
	window.routeMouseMove(centre(*first->children().front()));
	type(window, Key::L, commandShift);
	REQUIRE(window.choosing());
	type(window, Key::Right);
	type(window, Key::Enter);
	window.render();
	CHECK(screen.lenses().size() == 1);
}
