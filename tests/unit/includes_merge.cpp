/// @file
/// @brief How a screen's includes merge (ScreenIncludes.cpp, resolveIncludes()): the merged document entry for entry
/// and in its order, the file each entry came from, and the lines logged for an entry two includes define.

#include "ScreenIncludes.hpp"
#include "ScreenSources.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace {

/// @brief Writes a file, making its folder.
/// @param path The file.
/// @param text What it holds.
void write(const std::filesystem::path& path, const std::string& text) {
	std::filesystem::create_directories(path.parent_path());
	std::ofstream(path) << text;
}

/// @brief A fresh folder for one test case.
/// @param name Its name.
/// @return It, empty.
std::filesystem::path freshFolder(const std::string& name) {
	const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("affrescoui-includes-merge-" + name);
	std::filesystem::remove_all(folder);
	std::filesystem::create_directories(folder);
	return folder;
}

/// @brief A screen's includes merged, and what was logged meanwhile.
struct Merged {
	affresco::json document;                  ///< The screen, its includes merged.
	affresco::detail::SourceMap sources = {}; ///< Which file each entry came from.
	std::string logged = {};                  ///< The lines logged, each ending in a newline.
};

/// @brief Merges a screen's includes as Screen::fromString() does.
/// @param folder Where its includes are.
/// @param screen The screen's text.
/// @return The merge.
Merged merge(const std::filesystem::path& folder, std::string_view screen) {
	Merged merged{affresco::json::parse(screen)};
	affresco::setLogSink([&](affresco::LogLevel, std::string_view line) { merged.logged.append(line).append("\n"); });
	bool migrated = false;
	try {
		affresco::detail::resolveIncludes(merged.document, folder, migrated, {}, 0, &merged.sources);
	} catch(...) {
		affresco::setLogSink(nullptr);
		throw;
	}
	affresco::setLogSink(nullptr);
	CHECK_FALSE(migrated);
	return merged;
}

} // namespace

TEST_CASE("includes merge: each part's entries come first, the screen's win, and the earlier part over a later one") {
	const std::filesystem::path folder = freshFolder("order");
	write(folder / "a.json", R"({ "state": { "a": 0, "c": "a" }, "actions": { "go": { "do": "a" } } })");
	write(folder / "b.json", R"({ "state": { "d": 2, "a": "b" }, "tokens": { "gap": 4 } })");
	const Merged merged =
	    merge(folder, R"({ "format": "affrescoui-screen", "version": 2, "include": ["a.json", "b.json"],
	    "state": { "b": 1, "c": "own" }, "root": { "type": "label", "id": "hello", "text": "hi" } })");
	CHECK(merged.document.dump() ==
	      R"({"format":"affrescoui-screen","version":2,"state":{"d":2,"a":0,"c":"own","b":1},)"
	      R"("root":{"type":"label","id":"hello","text":"hi"},"actions":{"go":{"do":"a"}},"tokens":{"gap":4}})");
	CHECK(merged.logged ==
	      "AffrescoUI screen: include: b.json defines state.a, which an earlier include already defines: the earlier "
	      "one is kept\n");
	CHECK(merged.sources.ownerOf("/state/c").empty()); // the screen's own
	CHECK(merged.sources.ownerOf("/state/a") == (folder / "a.json").lexically_normal().generic_string());
	CHECK(merged.sources.ownerOf("/state/d") == (folder / "b.json").lexically_normal().generic_string());
	CHECK(merged.sources.ownerOf("/tokens/gap") == (folder / "b.json").lexically_normal().generic_string());
}

TEST_CASE("includes merge: menus and strings merge one level deeper, persist lists join, the screen's own keys stay") {
	const std::filesystem::path folder = freshFolder("deeper");
	write(folder / "part.json", R"({ "$schema": "x", "window": { "title": "part" }, "root": { "type": "label" },
	    "strings": { "en": { "hi": "part", "bye": "bye" }, "it": { "hi": "ciao" } },
	    "menus": { "file": { "open": { "label": "Open" } } }, "persist": ["state.a", "state.b"],
	    "state": { "same": 1 } })");
	write(folder / "nested" / "inner.json", R"({ "state": { "same": 1, "inner": true } })");
	write(folder / "outer.json", R"({ "include": "nested/inner.json", "state": { "outer": true } })");
	const Merged merged = merge(folder, R"({ "format": "affrescoui-screen", "version": 2,
	    "include": ["part.json", "outer.json"], "strings": { "en": { "hi": "own" } },
	    "menus": { "file": { "save": { "label": "Save" } }, "edit": "plain" }, "persist": ["state.b", "state.c"],
	    "root": { "type": "label", "id": "own" } })");
	CHECK(merged.document.dump() ==
	      R"({"format":"affrescoui-screen","version":2,"strings":{"en":{"hi":"own","bye":"bye"},"it":{"hi":"ciao"}},)"
	      R"("menus":{"file":{"open":{"label":"Open"},"save":{"label":"Save"}},"edit":"plain"},)"
	      R"("persist":["state.a","state.b","state.c"],"root":{"type":"label","id":"own"},"window":{"title":"part"},)"
	      R"("state":{"same":1,"inner":true,"outer":true}})");
	CHECK(merged.logged.empty()); // "same" is the same in both
	CHECK(merged.sources.ownerOf("/state/inner") ==
	      (folder / "nested" / "inner.json").lexically_normal().generic_string());
	CHECK(merged.sources.ownerOf("/strings/en/bye") == (folder / "part.json").lexically_normal().generic_string());
}

TEST_CASE("includes merge: two files that include each other stop where one would include itself") {
	const std::filesystem::path folder = freshFolder("cycle");
	write(folder / "a.json", R"({ "include": ["b.json"], "state": { "a": 1 } })");
	write(folder / "b.json", R"({ "include": ["a.json"], "state": { "b": 2 } })");
	const Merged merged = merge(folder, R"({ "include": ["a.json", "b.json"], "state": { "own": 0 } })");
	CHECK(merged.document.dump() == R"({"state":{"a":1,"b":2,"own":0}})");
	CHECK(merged.logged.empty());
}
