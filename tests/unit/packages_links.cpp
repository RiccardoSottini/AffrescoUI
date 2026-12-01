/// @file
/// @brief The `packages` service (PackagesVersions.cpp) and links: an app folder that is a link exports nothing, a
/// history folder that is a link is not read into an export, and a base app's linked folder is not copied into an
/// install.

#include "packages/PackagesService.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#ifndef _WIN32 // links need no rights on POSIX

using affresco::json;
namespace fs = std::filesystem;
namespace detail = affresco::detail;

namespace {

/// @brief Writes a file, making its folder.
/// @param path The file.
/// @param text What it holds.
void write(const fs::path& path, const std::string& text) {
	fs::create_directories(path.parent_path());
	std::ofstream(path, std::ios::binary) << text;
}

/// @brief A fresh folder for one test case.
/// @param name Its name.
/// @return It, empty, its links resolved.
fs::path freshFolder(const std::string& name) {
	const fs::path root = fs::temp_directory_path() / ("affrescoui-packages-links-" + name);
	fs::remove_all(root);
	fs::create_directories(root);
	return fs::canonical(root);
}

/// @brief Writes an app of one label: generated test data only.
/// @param folder Its folder (its manifest's).
/// @param id Its id.
void writeApp(const fs::path& folder, const std::string& id) {
	write(folder / "app.json", R"({ "format": "affrescoui-app", "version": 1, "id": ")" + id +
	                               R"(", "name": "Notes", "release": "1.0.0", "entry": "index.screen.json" })");
	write(folder / "index.screen.json", R"json({ "format": "affrescoui-screen", "version": 2,
		"window": { "title": "Notes" },
		"state": { "title": "Notes" },
		"program": { "app.lisp": { "count": "(defn count [] 1)" } },
		"root": { "type": "label", "id": "title", "text": "{{state.title}}" } })json");
}

/// @brief Changes an app by one commit, its window then closed.
/// @param folder Its folder (its manifest's).
/// @param data The host's data folder.
void changeApp(const fs::path& folder, const fs::path& data) {
	affresco::Screen screen = affresco::Screen::fromApp(folder, data, affresco::Screen::History::OnDisk);
	const auto error = screen.versions().commit(
	    {{"author", "user"},
		 {"message", "Count two"},
		 {"patch", {{{"op", "replace"}, {"path", "/program/app.lisp/count"}, {"value", "(defn count [] 2)"}}}}});
	REQUIRE_MESSAGE(!error, error.value_or(""));
}

/// @brief The grant the Launcher gets: examples, and the person's apps, writable.
/// @param top The test's folder.
/// @return It.
affresco::PackagesGrant grantIn(const fs::path& top) {
	affresco::PackagesGrant grant;
	grant.roots = {{"examples", top / "examples"}, {"apps", top / "apps"}};
	grant.writable = "apps";
	grant.dataDirectory = top / "data";
	return grant;
}

/// @brief The code of the failure a call of the service ends with.
/// @param work The call.
/// @return It, or "" if the call succeeded.
template <typename Work> std::string failureOf(const Work& work) {
	try {
		work();
	} catch(const detail::PackagesFailure& refused) {
		return refused.code();
	}
	return "";
}

} // namespace

TEST_CASE("packages links: an app folder that is a link is no app to export") {
	const fs::path top = freshFolder("app");
	writeApp(top / "elsewhere" / "notes", "notes");
	fs::create_directories(top / "apps");
	fs::create_directory_symlink(top / "elsewhere" / "notes", top / "apps" / "linked");
	const json arguments = {{"root", "apps"}, {"app", "linked"}, {"name", "Linked"}};
	CHECK(failureOf([&] { static_cast<void>(detail::exportVersion(grantIn(top), arguments, {})); }) == "notFound");
}

TEST_CASE("packages links: a history folder that is a link is not read into an export") {
	const fs::path top = freshFolder("history");
	writeApp(top / "examples" / "notes", "notes");
	writeApp(top / "apps" / "my-notes", "notes");
	changeApp(top / "apps" / "my-notes", top / "data");
	const json arguments = {{"root", "apps"}, {"app", "my-notes"}, {"name", "Two"}};
	// The commit lives only in the history: an export that read it carries the counted two
	REQUIRE(detail::exportVersion(grantIn(top), arguments, {})["package"].dump().find("(defn count [] 2)") !=
	        std::string::npos);

	// Each of the app's history folders moved away, and a link left in its place: the host would read none of them
	std::vector<fs::path> histories;
	for(const fs::directory_entry& entry : fs::directory_iterator(top / "data" / "apps"))
		if(entry.path().filename().string().starts_with("notes")) histories.push_back(entry.path());
	REQUIRE_FALSE(histories.empty());
	fs::create_directories(top / "moved");
	for(const fs::path& history : histories) {
		fs::rename(history, top / "moved" / history.filename());
		fs::create_directory_symlink(top / "moved" / history.filename(), history);
	}
	CHECK(detail::exportVersion(grantIn(top), arguments, {})["package"].dump().find("(defn count [] 2)") ==
	      std::string::npos);
}

TEST_CASE("packages links: a base app's folder that is a link is not copied into an install") {
	const fs::path top = freshFolder("base");
	writeApp(top / "examples" / "twin" / "json", "twin"); // as an app cloned into a granted root
	write(top / "secret" / "key.txt", "not the app's");
	fs::create_directory_symlink(top / "secret", top / "examples" / "twin" / "assets");
	writeApp(top / "apps" / "my-twin" / "json", "twin");
	changeApp(top / "apps" / "my-twin" / "json", top / "data");
	const affresco::PackagesGrant grant = grantIn(top);
	const json exported = detail::exportVersion(grant, {{"root", "apps"}, {"app", "my-twin"}, {"name", "Two"}}, {});
	REQUIRE(exported["package"]["kind"] == "changes");
	const json installed =
	    detail::installVersion(grant, {{"package", exported["package"]}, {"id", "copy"}, {"name", "Copy"}}, {});
	CHECK(installed["id"] == "copy");
	CHECK(fs::exists(top / "apps" / "copy" / "json" / "app.json"));
	CHECK_FALSE(fs::exists(top / "apps" / "copy" / "assets"));
	CHECK(fs::exists(top / "secret" / "key.txt"));
}

#endif
