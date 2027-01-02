/// @file
/// The person's small files beside an app's data (apps/ui/launcher/PersonFiles.cpp) and the strip's place kept in one
/// (apps/ui/launcher/Toolbox.cpp): a write that can't land says so, a file that can't be read gives no text, and a
/// strip's file that is corrupt, huge, of the wrong shape, out of the window or not a file puts the strip nowhere.

#include "../../../apps/ui/launcher/PersonFiles.hpp"
#include "../../../apps/ui/launcher/Toolbox.hpp"

#include <affresco/affresco.hpp>
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>

namespace {

/// A folder of its own under the system's temporary folder, removed with it.
struct Folder {
	std::filesystem::path path;   ///< The folder.
	std::filesystem::path locked; ///< The file a test takes the permissions from, given them back at the end.

	/// Makes it, empty.
	/// @param name Its name.
	explicit Folder(const std::string& name)
	    : path(std::filesystem::temp_directory_path() / ("affrescoui-person-files-" + name)),
	      locked(path / "locked.json") {
		std::filesystem::remove_all(path);
		std::filesystem::create_directories(path);
	}
	/// Removes it.
	~Folder() {
		std::error_code error;
		std::filesystem::permissions(locked, std::filesystem::perms::owner_all, std::filesystem::perm_options::replace,
		                             error);
		std::filesystem::remove_all(path, error);
	}
	Folder(const Folder&) = delete;            ///< It owns the folder.
	Folder& operator=(const Folder&) = delete; ///< It owns the folder.
};

/// Writes a file.
/// @param file The file.
/// @param text What it holds.
void write(const std::filesystem::path& file, const std::string& text) {
	std::ofstream out(file, std::ios::binary | std::ios::trunc);
	out << text;
}

/// The files a folder holds.
/// @param folder The folder.
/// @return How many.
std::size_t entries(const std::filesystem::path& folder) {
	std::size_t count = 0;
	for([[maybe_unused]] const auto& entry : std::filesystem::directory_iterator(folder)) ++count;
	return count;
}

} // namespace

TEST_CASE("person files: a write whose file can't be replaced says so, and leaves nothing of its own behind") {
	const Folder folder("rename");
	const std::filesystem::path file = folder.path / "toolbox.json";
	std::filesystem::create_directory(file); // a folder, with something in it, where the file goes
	write(file / "kept", "x");
	CHECK_FALSE(host::writePersonFile(file, "{}"));
	CHECK(std::filesystem::is_directory(file));
	CHECK(entries(folder.path) == 1U); // no written copy left over
	CHECK_FALSE(host::saveToolboxPlace(file, affresco::Vec2{0.5f, 0.5f}));
	CHECK(entries(folder.path) == 1U);
}

TEST_CASE("person files: a write lands whole, and is read back") {
	const Folder folder("write");
	const std::filesystem::path file = folder.path / "deeper" / "forms.json";
	REQUIRE(host::writePersonFile(file, "{\"pinned\":\"tile\"}"));
	CHECK(host::readPersonFile(file, 64U) == std::optional<std::string>{"{\"pinned\":\"tile\"}"});
	CHECK(host::readPersonFile(file, 4U) == std::nullopt); // too big
	CHECK(entries(file.parent_path()) == 1U);
}

#ifndef _WIN32
TEST_CASE("person files: a file that can't be read gives no text, not an empty one") {
	const Folder folder("unreadable");
	const std::filesystem::path& file = folder.locked;
	write(file, R"({"strip":[0.5,0.5]})");
	std::filesystem::permissions(file, std::filesystem::perms::none, std::filesystem::perm_options::replace);
	if(std::ifstream(file).good()) return; // a user every file is readable to (root): nothing to check
	CHECK(host::readPersonFile(file, 4096U) == std::nullopt);
	CHECK(host::loadToolboxPlace(file) == std::nullopt);
}
#endif

TEST_CASE("toolbox file: the strip's place comes back, and a file that isn't one puts it nowhere") {
	const Folder folder("strip");
	const std::filesystem::path file = folder.path / "toolbox.json";
	REQUIRE(host::saveToolboxPlace(file, affresco::Vec2{1.0f, 0.25f}));
	CHECK(host::loadToolboxPlace(file) == std::optional<affresco::Vec2>{affresco::Vec2{1.0f, 0.25f}});

	for(const std::string text :
	    {"", "{", "null", "[]", R"({"strip":[0.5]})", R"({"strip":[0.5,0.5,0.5]})", R"({"strip":["0.5",0.5]})",
	     R"({"strip":{"x":0.5,"y":0.5}})", R"({"strip":[1.5,0.5]})", R"({"strip":[0.5,-0.1]})",
	     R"({"strip":[1e999,0.5]})", R"({"pinned":"tile"})"}) {
		CAPTURE(text);
		write(file, text);
		CHECK(host::loadToolboxPlace(file) == std::nullopt);
	}
	write(file, R"({"strip":[0.5,0.5],"padding":")" + std::string(8192, ' ') + "\"}"); // huge
	CHECK(host::loadToolboxPlace(file) == std::nullopt);
	std::filesystem::remove(file);
	std::filesystem::create_directory(file); // a folder
	CHECK(host::loadToolboxPlace(file) == std::nullopt);
	CHECK(host::loadToolboxPlace(folder.path / "none.json") == std::nullopt);
	CHECK(host::loadToolboxPlace({}) == std::nullopt);
	CHECK_FALSE(host::saveToolboxPlace({}, affresco::Vec2{0.5f, 0.5f}));
}

TEST_CASE("toolbox file: each app has its own, and an app's place is never another's") {
	const Folder folder("apps");
	const std::filesystem::path one = host::toolboxFile(folder.path, "one", {});
	const std::filesystem::path two = host::toolboxFile(folder.path, "two", {});
	REQUIRE_FALSE(one.empty());
	CHECK(one != two);
	REQUIRE(host::saveToolboxPlace(one, affresco::Vec2{0.0f, 0.0f}));
	CHECK(host::loadToolboxPlace(two) == std::nullopt);
	CHECK(host::toolboxFile({}, "one", {}).empty()); // no data folder: nothing kept
}
