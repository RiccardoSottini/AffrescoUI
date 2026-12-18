/// @file
/// The `tile` form (format/src/forms/TileForm.hpp, Screen::tileForm()): the one a document writes, else one derived
/// from the shapes: the current item a state key names, bounded literal text, and the tile of three examples' shapes,
/// the same in both notations and every time.
#include "Headless.hpp"
#include "TileForm.hpp"
#include <affresco/affresco.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/format/Shapes.hpp>
#include <doctest/doctest.h>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::format::Collection;
using affresco::format::currentTileItem;
using affresco::format::derivedTile;
using affresco::format::TileItem;
using affresco::format::TileSource;
using affresco::format::tileText;

namespace {

/// A collection of records with a title role and, if @p progress, a progress role.
/// @param items Its items.
/// @param progress Whether `done` plays the progress role.
/// @return The collection.
Collection records(json items, bool progress = false) {
	Collection collection;
	collection.address = "/root/children/0";
	collection.items = std::move(items);
	collection.shape.identity = "id";
	collection.shape.roles["title"] = "name";
	if(progress) collection.shape.roles["progress"] = "done";
	return collection;
}

/// The title of a current item.
/// @param item The item, if any.
/// @return Its title, or "" for none.
std::string titleOf(const std::optional<TileItem>& item) { return item ? item->title : std::string(); }

/// The rendering check's screens' folder, where their files (images/badge.png) are.
/// @return It.
std::filesystem::path screensFolder() {
	return std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "../tests/render/screens";
}

/// A test screen's text.
/// @param file The file, in screensFolder().
/// @return Its content.
std::string screenText(const std::string& file) {
	std::ifstream stream(screensFolder() / file);
	REQUIRE(stream);
	return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

/// The child of a node with an id.
/// @param node The node.
/// @param id The id.
/// @return It, or nullptr.
const json* childOf(const json& node, const std::string& id) {
	const auto children = node.find("children");
	if(children == node.end() || !children->is_array()) return nullptr;
	for(const json& child : *children)
		if(child.is_object() && child.value("id", "") == id) return &child;
	return nullptr;
}

/// The tile an example's shapes derive, loaded as the host opens it and built in a window never shown.
/// @param folder The example's folder (an app).
/// @return Its derived tile.
json tileOf(const std::filesystem::path& folder) {
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(1280, 800, clock);
	affresco::Screen screen = affresco::Screen::fromApp(folder, {}, affresco::Screen::History::InMemory);
	screen.setPlaceholderTypes(true);
	screen.build(*window);
	window->render();
	json tile = screen.tileForm(false);    // the derivation, even where the app writes its own tile
	CHECK(screen.tileForm(false) == tile); // deterministic
	return tile;
}

} // namespace

TEST_CASE("forms tile: text is one line, bounded, and never an expression") {
	CHECK(tileText("Morning run", 48) == "Morning run");
	CHECK(tileText("two\nlines", 48) == "two lines");
	CHECK(tileText("{{state.secret}}", 48) == "{ {state.secret}}");
	CHECK(tileText("{{{x", 48) == "{ { {x");
	CHECK(tileText("abcdef", 3) == "abc\xE2\x80\xA6");
	CHECK(tileText("ab cdef", 3) == "ab\xE2\x80\xA6");                                // no space before the ellipsis
	CHECK(tileText("\xC3\xA9\xC3\xA9\xC3\xA9", 2) == "\xC3\xA9\xC3\xA9\xE2\x80\xA6"); // cut between code points
	CHECK(tileText(std::string(10000, 'x'), affresco::format::maxTileItem).size() ==
	      affresco::format::maxTileItem + 3U);
}

TEST_CASE("forms tile: the current item is the one a state key names") {
	const std::vector<Collection> lists{records(
	    json::array({{{"id", "a"}, {"name", "Alpha"}, {"done", 0.25}}, {{"id", "b"}, {"name", "Beta"}}}), true)};
	SUBCASE("by identity") {
		const TileItem item = currentTileItem(lists, {{"selected", "a"}}).value_or(TileItem{});
		CHECK(item.title == "Alpha");
		CHECK(item.progress.value_or(-1.0) == doctest::Approx(0.25));
	}
	SUBCASE("as the item itself") {
		const TileItem item =
		    currentTileItem(lists, {{"current", {{"id", "z"}, {"name", "Zeta"}, {"done", 40}}}}).value_or(TileItem{});
		CHECK(item.title == "Zeta");
		CHECK(item.progress.value_or(-1.0) == doctest::Approx(0.4)); // above 1: a percentage
	}
	SUBCASE("by index, only when no key names one by identity") {
		CHECK(titleOf(currentTileItem(lists, {{"currentPage", 1}})) == "Beta");
		CHECK(titleOf(currentTileItem(lists, {{"currentPage", 1}, {"selectedId", "a"}})) == "Alpha");
		CHECK(!currentTileItem(lists, {{"currentPage", 7}}));
	}
	SUBCASE("the stronger word first, then the state's order") {
		CHECK(titleOf(currentTileItem(lists, {{"selected", "a"}, {"playing", "b"}})) == "Beta");
		CHECK(titleOf(currentTileItem(lists, {{"selectedOne", "b"}, {"selected", "a"}})) == "Beta");
	}
	SUBCASE("words are whole, and flags and unknown items are nothing") {
		CHECK(!currentTileItem(lists, {{"unselected", "a"}}));
		CHECK(!currentTileItem(lists, {{"isPlaying", true}, {"selected", nullptr}, {"current", "nobody"}}));
		CHECK(!currentTileItem(lists, json::array()));
	}
	SUBCASE("a collection without a title role has no current item") {
		std::vector<Collection> untitled = lists;
		untitled[0].shape.roles.clear();
		CHECK(!currentTileItem(untitled, {{"selected", "a"}}));
	}
}

TEST_CASE("forms tile: the derived tile") {
	const std::vector<Collection> lists{
	    records(json::array({{{"id", "a"}, {"name", "{{state.token}}"}, {"done", 1}}}), true)};
	const json state = {{"selected", "a"}};
	TileSource source;
	source.title = "Habits";
	source.icon = "assets/icon.png";
	source.collections = lists;
	source.state = &state;
	const json tile = derivedTile(source);
	CHECK(tile["id"] == "tile");
	REQUIRE(childOf(tile, "tileIcon"));
	CHECK((*childOf(tile, "tileIcon"))["file"] == "assets/icon.png");
	CHECK((*childOf(tile, "tileTitle"))["text"] == "Habits");
	CHECK((*childOf(tile, "tileItem"))["text"] == "{ {state.token}}"); // data never becomes an expression
	REQUIRE(childOf(tile, "tileProgress"));
	CHECK((*childOf(tile, "tileProgress"))["children"][0]["width"] == "100%");

	SUBCASE("no icon and no current item: the name alone") {
		source.icon.clear();
		source.state = nullptr;
		const json bare = derivedTile(source);
		CHECK(bare["children"].size() == 1U);
		CHECK((*childOf(bare, "tileTitle"))["anchors"]["left"] == 16);
	}
}

TEST_CASE("forms tile: a written tile form is the document's own") {
	const json node = {{"id", "tile"}, {"children", json::array()}};
	CHECK(*affresco::format::writtenTile({{"forms", {{"tile", {{"node", node}}}}}}) == node);
	CHECK(!affresco::format::writtenTile({{"forms", {{"mini", {{"node", node}}}}}}));
	CHECK(!affresco::format::writtenTile({{"forms", {{"tile", {{"node", "x"}}}}}}));
	CHECK(!affresco::format::writtenTile(json::array()));
}

TEST_CASE("forms tile: three examples' tiles, from their shapes, the same in both notations") {
	const std::filesystem::path examples = AFFRESCOUI_EXAMPLES_DIRECTORY;
	struct Expected {
		const char* app = "";   ///< The example's folder.
		const char* title = ""; ///< The tile's title.
		const char* item = "";  ///< The current item's title; "" for none.
	};
	for(const Expected& expected : {Expected{"tempo", "Tempo", "Late Night Code"}, Expected{"streak", "Streak", ""},
	                                Expected{"flow", "Flow", ""}}) {
		// Tempo's current playlist, by index; Streak's habits are records reached through computed indexes and Flow
		// selects nothing at first: their tiles hold the name alone, until they write a tile form
		CAPTURE(std::string(expected.app));
		const json tile = tileOf(examples / expected.app / "json");
		CHECK(tileOf(examples / expected.app / "lisp") == tile);
		REQUIRE(childOf(tile, "tileTitle"));
		CHECK((*childOf(tile, "tileTitle"))["text"] == std::string(expected.title));
		const json* item = childOf(tile, "tileItem");
		CHECK((item ? (*item)["text"].get<std::string>() : std::string()) == std::string(expected.item));
	}
}

TEST_CASE("forms tile: the rendering check's tile is the one derived from its source screen") {
	const std::filesystem::path screens =
	    std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "../tests/render/screens";
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock);
	std::ifstream file(screens / "forms-tile-source.screen.json");
	std::ifstream drawn(screens / "forms-tile.screen.json");
	REQUIRE(file);
	REQUIRE(drawn);
	const std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	affresco::Screen source = affresco::Screen::fromString(content, screens); // in memory: nothing written
	source.build(*window);
	CHECK(source.tileForm() == json::parse(drawn)["root"]); // the drawn tile follows the derivation
}

TEST_CASE("forms tile: a written tile is the app's own, and the derived one is there on request") {
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock);
	json document = json::parse(screenText("forms-tile-source.screen.json"));
	const json derived = json::parse(screenText("forms-tile.screen.json"))["root"];
	const json own = {{"id", "ownTile"}, {"children", json::array()}};
	document["forms"] = {{"tile", {{"node", own}}}};
	affresco::Screen screen = affresco::Screen::fromString(document.dump(), screensFolder());
	screen.build(*window);
	CHECK(screen.tileForm() == own);
	CHECK(screen.tileForm(false) == derived); // what a host without the app's data layer draws
}

TEST_CASE("forms tile: one redraw of a tile's screen, its state changed by a revision as the host's tiles do") {
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(288, 180, clock);
	affresco::Screen tile = affresco::Screen::fromString(screenText("forms-tile.screen.json"), screensFolder());
	tile.build(*window);
	window->render();
	const std::uint64_t updates = tile.lastUpdate().updates;
	window->render();
	CHECK(tile.lastUpdate().updates == updates); // idle: no update, so the host's tiles draw nothing
	json state = json::parse(tile.stateJson());
	constexpr int redraws = 20;
	const auto start = std::chrono::steady_clock::now();
	for(int redraw = 0; redraw < redraws; ++redraw) {
		state["playing"] = redraw % 2 == 0 ? "harbour" : "tide";
		const json revision = {{"author", "host"},
		                       {"message", "the app's state"},
		                       {"patch", json::array({{{"op", "replace"}, {"path", "/state"}, {"value", state}}})}};
		std::string error;
		REQUIRE_MESSAGE(tile.applyRevision(revision.dump(), &error), error);
		window->render();
	}
	const double each =
	    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / redraws;
	CHECK(tile.lastUpdate().updates > updates); // every change counted, as the host reads it
	MESSAGE("a tile's state revision and update, without the GPU: " << each << " ms");
}
