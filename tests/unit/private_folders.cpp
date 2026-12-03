/// @file
/// @brief The folders a screen's data goes in (StateFile.hpp, makePrivateFolders()): each new one its owner's only,
/// and one that is already there as it was.

#include "StateFile.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#ifndef _WIN32 // Windows has no such permissions

#include <sys/stat.h>

namespace {

namespace fs = std::filesystem;

/// @brief A fresh folder for one test case.
/// @param name Its name.
/// @return It, empty.
fs::path freshFolder(const std::string& name) {
	const fs::path folder = fs::temp_directory_path() / ("affrescoui-private-folders-" + name);
	fs::remove_all(folder);
	fs::create_directories(folder);
	return folder;
}

/// @brief A folder's permissions.
/// @param folder The folder.
/// @return Them.
fs::perms permissionsOf(const fs::path& folder) { return fs::status(folder).permissions() & fs::perms::mask; }

} // namespace

TEST_CASE("private folders: each new folder is its owner's only, and one already there keeps its permissions") {
	const fs::path base = freshFolder("new");
	fs::permissions(base, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec |
	                          fs::perms::others_read | fs::perms::others_exec);
	const fs::perms before = permissionsOf(base);
	std::error_code error; // with the usual umask (022), create_directories() would make them 0755
	affresco::detail::makePrivateFolders(base / "a" / "b" / "c", error);
	CHECK_FALSE(error);
	CHECK(permissionsOf(base) == before);
	for(const fs::path& made : {base / "a", base / "a" / "b", base / "a" / "b" / "c"})
		CHECK(permissionsOf(made) == fs::perms::owner_all);

	fs::permissions(base / "a", fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec);
	affresco::detail::makePrivateFolders(base / "a" / "d", error); // an existing parent keeps what it has
	CHECK_FALSE(error);
	CHECK(permissionsOf(base / "a") == (fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec));
	CHECK(permissionsOf(base / "a" / "d") == fs::perms::owner_all);
}

TEST_CASE("private folders: a new folder is exactly its owner's whatever the umask, and a link is left as it is") {
	const fs::path base = freshFolder("umask");
	const ::mode_t previous = ::umask(0277); // takes the owner's own write away, and nothing from the others
	std::error_code error;
	affresco::detail::makePrivateFolders(base / "a" / "b", error);
	::umask(0);
	affresco::detail::makePrivateFolders(base / "c", error); // nothing taken: never more than the owner's
	::umask(previous);
	CHECK_FALSE(error);
	CHECK(permissionsOf(base / "a") == fs::perms::owner_all);
	CHECK(permissionsOf(base / "a" / "b") == fs::perms::owner_all);
	CHECK(permissionsOf(base / "c") == fs::perms::owner_all);

	const fs::path target = freshFolder("umask-target");
	fs::permissions(target, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec);
	fs::create_directory_symlink(target, base / "link");
	affresco::detail::makePrivateFolders(base / "link", error); // there already, through a link: kept as it is
	CHECK_FALSE(error);
	CHECK(permissionsOf(target) == (fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec));
	fs::remove(base / "link");
	fs::create_directory_symlink(base / "nowhere", base / "dangling");
	affresco::detail::makePrivateFolders(base / "dangling", error); // a link to nothing isn't followed to make it
	CHECK(error);
	CHECK_FALSE(fs::exists(base / "nowhere"));
}

TEST_CASE("private folders: a folder there already is no error, and a file in the way is") {
	const fs::path base = freshFolder("errors");
	std::error_code error;
	affresco::detail::makePrivateFolders(base, error);
	CHECK_FALSE(error);
	std::ofstream(base / "file") << "x";
	affresco::detail::makePrivateFolders(base / "file", error);
	CHECK(error);
	affresco::detail::makePrivateFolders(base / "file" / "below", error);
	CHECK(error);
	CHECK(fs::is_regular_file(base / "file"));
}

TEST_CASE("private folders: a screen's data file makes its folders its owner's only") {
	const fs::path base = freshFolder("screen");
	affresco::Screen screen = affresco::Screen::fromString(
	    R"({ "format": "affrescoui-screen", "version": 2, "root": { "type": "label", "id": "hello" } })");
	screen.setDataFile(base / "data" / "app" / "data.sqlite");
	CHECK(permissionsOf(base / "data") == fs::perms::owner_all);
	CHECK(permissionsOf(base / "data" / "app") == fs::perms::owner_all);
}

#endif
