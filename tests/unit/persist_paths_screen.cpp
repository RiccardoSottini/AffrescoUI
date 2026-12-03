/// @file
/// @brief The "persist" paths are read from the document once and kept: every save writes exactly the places the list
/// names, a revision can't change them, and the state file is read back whole, whatever its size and line breaks.

#include "Headless.hpp"

#include <affresco/Screen.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// @brief A screen with two persisted places and one that isn't.
constexpr const char* persisting = R"json({
	"format": "affrescoui-screen", "version": 2,
	"state": { "count": 0, "dirty": false, "loose": 0, "notes": "" },
	"persist": ["state.count", "state.dirty"],
	"actions": {
		"count": [{ "increment": "state.count" }],
		"dirty": [{ "toggle": "state.dirty" }],
		"loose": [{ "increment": "state.loose" }]
	},
	"root": { "type": "panel", "id": "root" }
})json";

/// @brief Reads a file whole.
/// @param path The file.
/// @return Its text.
std::string readText(const std::filesystem::path& path) {
	std::ifstream in(path, std::ios::binary);
	return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

/// @brief A folder of its own for one case, emptied before and after.
struct Folder {
	std::filesystem::path path; ///< The folder.

	/// @brief Makes the folder, empty.
	/// @param name Its name under the temporary folder.
	explicit Folder(const std::string& name) : path(std::filesystem::temp_directory_path() / name) {
		std::filesystem::remove_all(path);
		std::filesystem::create_directories(path / "data");
		std::ofstream(path / "persist.screen.json") << persisting;
	}
	Folder(const Folder&) = delete;
	Folder& operator=(const Folder&) = delete;
	Folder(Folder&&) = delete;
	Folder& operator=(Folder&&) = delete;

	/// @brief Removes the folder (Windows may keep a file a screen still has open: the next run empties it first).
	~Folder() {
		std::error_code ignored;
		std::filesystem::remove_all(path, ignored);
	}

	/// @brief The state file the screen keeps.
	/// @return Its path.
	[[nodiscard]] std::filesystem::path stateFile() const { return path / "data" / "persist.state.json"; }
};

} // namespace

TEST_CASE("persist paths: every save writes the places the list names, the same as the first, and only those") {
	const Folder folder("affrescoui-unit-persist-paths");
	const ManualClock clock;
	const auto window = createHeadlessWindow(200, 100, clock);
	affresco::Screen screen = affresco::Screen::fromFile(folder.path / "persist.screen.json", folder.path / "data",
	                                                     affresco::Screen::History::InMemory);
	screen.build(*window);
	window->render();
	std::filesystem::remove(folder.stateFile());

	screen.runAction("loose", window->root());
	window->render();
	CHECK_FALSE(std::filesystem::exists(folder.stateFile())); // not a persisted place

	screen.runAction("count", window->root());
	window->render();
	CHECK(json::parse(readText(folder.stateFile())) == json{{"/count", 1}, {"/dirty", false}});
	screen.runAction("dirty", window->root());
	window->render();
	CHECK(json::parse(readText(folder.stateFile())) == json{{"/count", 1}, {"/dirty", true}});

	std::string error; // a revision never changes the list: it's a capability the host grants
	CHECK_FALSE(screen.applyRevision(R"json({"author": "agent", "message": "m",
		"set": {"/persist": ["state.count", "state.dirty", "state.loose"]}})json",
	                                 &error));
	CHECK_FALSE(error.empty());
	screen.runAction("loose", window->root());
	screen.runAction("count", window->root());
	window->render();
	CHECK(json::parse(readText(folder.stateFile())) == json{{"/count", 2}, {"/dirty", true}});
}

TEST_CASE("persist paths: the state file is read back whole, with Windows line breaks and a value larger than a page") {
	const Folder folder("affrescoui-unit-persist-read");
	const std::string notes(100000, 'n'); // not persisted: the file's value for it is ignored
	const std::string text =
	    "{\r\n  \"/count\": 41,\r\n  \"/dirty\": true,\r\n  \"/notes\": \"" + notes + "\"\r\n}\r\n";
	std::ofstream(folder.stateFile(), std::ios::binary) << text;

	const affresco::Screen screen = affresco::Screen::fromFile(
	    folder.path / "persist.screen.json", folder.path / "data", affresco::Screen::History::InMemory);
	const json state = json::parse(screen.stateJson());
	CHECK(state["count"] == 41);
	CHECK(state["dirty"] == true);
	CHECK(state["notes"] == "");

	std::ofstream(folder.stateFile(), std::ios::binary | std::ios::trunc) << R"({"/count": 7, "/dirty": "yes")";
	const affresco::Screen cut = affresco::Screen::fromFile(folder.path / "persist.screen.json", folder.path / "data",
	                                                        affresco::Screen::History::InMemory);
	CHECK(json::parse(cut.stateJson())["count"] == 0); // a file cut short isn't one the screen wrote: its own state
}
