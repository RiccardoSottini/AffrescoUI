/// @file
/// The small files the host keeps for the person (apps/ui/launcher/PersonFiles.cpp and its users): the strip's place
/// (toolbox.json), read back from files that are corrupt, too big, another app's or a folder, and written only where
/// a file can be; and the files an earlier host wrote (the lenses, the pinned form, the portals, and the Layers view
/// state of a host that had the Layers tool), still read the same, with nothing a removed tool kept in the way.
#include "../../../apps/ui/launcher/Forms.hpp"
#include "../../../apps/ui/launcher/Lenses.hpp"
#include "../../../apps/ui/launcher/PersonFiles.hpp"
#include "../../../apps/ui/launcher/Portals.hpp"
#include "../../../apps/ui/launcher/Toolbox.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using affresco::Screen;
using affresco::format::LensChoice;

namespace {

/// A data folder of its own under the system's temporary folder, removed with it.
struct Folder {
	std::filesystem::path path; ///< The folder.

	/// Makes it, empty.
	/// @param name Its name, under the system's temporary folder.
	explicit Folder(const std::string& name)
	    : path(std::filesystem::temp_directory_path() / ("affrescoui-person-files-" + name)) {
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

/// Writes a file as another program would, folders and all.
/// @param file The file.
/// @param text What it holds.
void writeText(const std::filesystem::path& file, std::string_view text) {
	std::filesystem::create_directories(file.parent_path());
	std::ofstream out(file, std::ios::binary | std::ios::trunc);
	out.write(text.data(), static_cast<std::streamsize>(text.size()));
}

/// Whether a folder still holds a file being written (writePersonFile()'s "<name>.new-..." names).
/// @param folder The folder.
/// @return true if one is left.
bool leftWriting(const std::filesystem::path& folder) {
	return std::ranges::any_of(std::filesystem::directory_iterator(folder),
	                           [](const std::filesystem::directory_entry& entry) {
		                           return entry.path().filename().string().contains(".new-");
	                           });
}

} // namespace

TEST_CASE("person files: the strip's place is written for the person alone and read back") {
	const Folder folder("strip");
	const std::filesystem::path file = host::toolboxFile(folder.path, "notes", folder.path / "app");
	CHECK(file == Screen::appDataDirectory(folder.path, "notes") / "toolbox.json");
	CHECK(host::toolboxFile("", "notes", folder.path / "app").empty()); // no data folder: nothing kept
	CHECK_FALSE(host::saveToolboxPlace({}, {0.5f, 0.5f}));
	CHECK_FALSE(host::loadToolboxPlace({}).has_value());
	CHECK_FALSE(host::loadToolboxPlace(file).has_value()); // none yet

	REQUIRE(host::saveToolboxPlace(file, {0.25f, 1.0f}));
	CHECK_FALSE(leftWriting(file.parent_path()));
	const std::optional<affresco::Vec2> read = host::loadToolboxPlace(file);
	REQUIRE(read.has_value());
	CHECK(read.transform([](affresco::Vec2 place) { return place.x; }).value_or(-1.0f) == doctest::Approx(0.25f));
	CHECK(read.transform([](affresco::Vec2 place) { return place.y; }).value_or(-1.0f) == doctest::Approx(1.0f));
}

TEST_CASE("person files: a strip file that is corrupt, of another shape or out of range keeps the default place") {
	const Folder folder("strip-bad");
	const std::filesystem::path file = folder.path / "toolbox.json";
	for(const std::string_view text :
	    {std::string_view(""), std::string_view(R"({"strip": [0.5, 0.5)"), std::string_view("\xff\xfe\x00{", 4),
	     std::string_view(R"([0.5, 0.5])"), std::string_view(R"({"strip": "0.5 0.5"})"),
	     std::string_view(R"({"strip": [0.5]})"), std::string_view(R"({"strip": [0.5, 0.5, 0.5]})"),
	     std::string_view(R"({"strip": ["0.5", 0.5]})"), std::string_view(R"({"strip": [1.5, 0.5]})"),
	     std::string_view(R"({"strip": [0.5, -0.01]})"), std::string_view(R"({"strip": [1e999, 0.5]})"),
	     std::string_view(R"({"strip": {"x": 0.5, "y": 0.5}})"), std::string_view(R"({"tool": 6})")}) {
		CAPTURE(text);
		writeText(file, text);
		CHECK_FALSE(host::loadToolboxPlace(file).has_value());
	}
	// More than a strip file can hold is refused whole, even when what it starts with is a place
	writeText(file, R"({"strip": [0.5, 0.5], "pad": ")" + std::string(8192, 'x') + R"("})");
	CHECK_FALSE(host::loadToolboxPlace(file).has_value());
	// Keys it doesn't know (a later host's) leave the place it does
	writeText(file, R"({"strip": [0.5, 0.75], "tool": 3})");
	CHECK(host::loadToolboxPlace(file).has_value());
}

TEST_CASE("person files: a strip file that is a folder or a link is never read, and never written through") {
	const Folder folder("strip-folder");
	const std::filesystem::path file = folder.path / "toolbox.json";
	std::filesystem::create_directories(file / "inside");
	CHECK_FALSE(host::loadToolboxPlace(file).has_value());
	CHECK_FALSE(host::saveToolboxPlace(file, {0.5f, 0.5f})); // a folder can't be replaced: not written
	CHECK(std::filesystem::is_directory(file / "inside"));
	CHECK_FALSE(leftWriting(folder.path)); // and nothing half-written is left beside it
#ifndef _WIN32
	const std::filesystem::path elsewhere = folder.path / "elsewhere.json";
	writeText(elsewhere, "{\"strip\": [0.5, 0.5]}");
	const std::filesystem::path linked = folder.path / "linked" / "toolbox.json";
	std::filesystem::create_directories(linked.parent_path());
	std::filesystem::create_symlink(elsewhere, linked);
	CHECK_FALSE(host::loadToolboxPlace(linked).has_value());
#endif
}

TEST_CASE("person files: writing over a folder says it wasn't written") {
	const Folder folder("write-folder");
	const std::filesystem::path file = folder.path / "lenses.json";
	std::filesystem::create_directories(file);
	CHECK_FALSE(host::writePersonFile(file, "{}"));
	CHECK(std::filesystem::is_directory(file));
	CHECK_FALSE(leftWriting(folder.path));
}

TEST_CASE("person files: another app's strip file, or another place's of the same id, is never read") {
	const Folder folder("strip-apps");
	const std::filesystem::path one = host::toolboxFile(folder.path, "notes", folder.path / "one");
	const std::filesystem::path two = host::toolboxFile(folder.path, "notes", folder.path / "two");
	const std::filesystem::path other = host::toolboxFile(folder.path, "board", folder.path / "board");
	CHECK(one != two);
	CHECK(one != other);
	REQUIRE(host::saveToolboxPlace(one, {0.1f, 0.2f}));
	CHECK_FALSE(host::loadToolboxPlace(two).has_value());
	CHECK_FALSE(host::loadToolboxPlace(other).has_value());
	// The other files of the same folder aren't a strip file
	writeText(one.parent_path() / "lenses.json", "{\"lenses\": []}");
	CHECK(host::loadToolboxPlace(one).has_value());
}

TEST_CASE("person files: the files an earlier host wrote read the same, beside its Layers view state") {
	const Folder folder("earlier");
	const std::filesystem::path data = Screen::appDataDirectory(folder.path, "notes", folder.path / "app");
	// As the earlier host wrote them (one tab, a new line only after the forms' file), its Layers state included
	writeText(data / "layers.json", "{\n\t\"hidden\": [\n\t\t\"feature:search\"\n\t],\n\t\"shown\": [\n\t\t3\n\t],"
	                                "\n\t\"version\": 1\n}\n");
	writeText(data / "lenses.json", "{\n\t\"lenses\": [\n\t\t{\n\t\t\t\"address\": \"/root/children/0\",\n\t\t\t"
	                                "\"lens\": \"lens.board\",\n\t\t\t\"mapping\": {\n\t\t\t\t\"status\": "
	                                "\"state\"\n\t\t\t}\n\t\t}\n\t]\n}");
	writeText(data / "forms.json", "{\n\t\"pinned\": \"narrow\"\n}\n");
	writeText(data / "portals.json", "{\n\t\"portals\": [\n\t\t{\n\t\t\t\"address\": \"#transport\",\n\t\t\t\"item\": "
	                                 "null,\n\t\t\t\"pinned\": true,\n\t\t\t\"position\": [\n\t\t\t\t120.0,\n\t\t\t\t"
	                                 "80.0\n\t\t\t],\n\t\t\t\"size\": [\n\t\t\t\t320.0,\n\t\t\t\t48.0\n\t\t\t]\n\t\t}"
	                                 "\n\t],\n\t\"version\": 1\n}");
	const std::filesystem::path location = folder.path / "app";

	const std::vector<LensChoice> lenses =
	    host::loadLenses(host::lensesFile(folder.path, "notes", location)).value_or(std::vector<LensChoice>{});
	REQUIRE(lenses.size() == 1);
	CHECK(lenses[0].lens == "lens.board");
	CHECK(lenses[0].mapping == affresco::json{{"status", "state"}});
	CHECK(host::loadPinnedForm(host::formsFile(folder.path, "notes", location)).value_or("") == "narrow");
	const std::vector<host::PortalPlace> portals = host::loadPortals(host::portalsFile(folder.path, "notes", location));
	REQUIRE(portals.size() == 1);
	CHECK(portals[0].spec.address == "#transport");
	CHECK(portals[0].size.x == doctest::Approx(320.0f));
	// No strip file yet: the strip opens where it always did, and the Layers state is neither read nor removed
	CHECK_FALSE(host::loadToolboxPlace(host::toolboxFile(folder.path, "notes", location)).has_value());
	REQUIRE(host::saveToolboxPlace(host::toolboxFile(folder.path, "notes", location), {0.5f, 0.0f}));
	CHECK(std::filesystem::is_regular_file(data / "layers.json"));
}
