/// @file
/// The formats of packages and of features' manifests. Packages (schema/affrescoui-package.schema.json, Package.hpp):
/// the schema accepts a minimal package of each kind and refuses an unknown key, an operation other than add, remove
/// and replace in the base's delta, and a whole app without its files; a document's tree is the same whatever the order
/// of its keys, and another when a value changes. Manifests (schema/affrescoui-feature.schema.json): the schema accepts
/// every example's feature.json, and refuses an unknown key, kind of need or version.

#include <affresco/format/Package.hpp>

// The tool's own schema checker (tools/affrescoui/Schema.hpp), which `affrescoui check` uses: compiled in here, since
// it is no library's
#include "../../tools/affrescoui/Schema.cpp" // NOLINT(bugprone-suspicious-include)

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>

using affresco::json;

namespace {

/// One of the repository's schemas.
/// @param name What it describes: "package" or "feature".
/// @return It.
json schemaOf(const std::string& name) {
	std::ifstream file(std::string(AFFRESCOUI_EXAMPLES_DIRECTORY) + "/../schema/affrescoui-" + name + ".schema.json");
	return json::parse(file);
}

/// A minimal package of kind "changes": generated test data only.
/// @return It.
json minimalChanges() {
	return json::parse(R"json({
	"format": "affrescoui-package", "version": 1, "kind": "changes", "name": "Compact cards", "release": "1.0.0",
	"engine": "0.9.0",
	"base": { "app": "notes", "name": "Notes", "notation": "json",
	          "tree": "sha256:0000000000000000000000000000000000000000000000000000000000000000",
	          "delta": [ { "op": "replace", "path": "/state/title", "value": "Notes" },
	                     { "op": "remove", "path": "/state/compact" } ] },
	"document": { "state": { "title": "Compact notes" } }
	})json");
}

/// A minimal package of kind "app": a minimal one of kind "changes" with the base app's files.
/// @return It.
json minimalApp() {
	json package = minimalChanges();
	package["kind"] = "app";
	package["base"]["release"] = "2.1.0";
	package["base"]["files"] =
	    json::parse(R"json({ "app.json": { "text": "{}" }, "assets/icon.png": { "data": "iVBORw0K" } })json");
	return package;
}

/// Whether the package schema accepts a value.
/// @param value The value.
/// @return Whether it does.
bool accepted(const json& value) { return affresco::cli::Schema(schemaOf("package")).check(value).empty(); }

} // namespace

TEST_CASE("package format: the schema accepts a minimal package of each kind") {
	CHECK(accepted(minimalChanges()));
	CHECK(accepted(minimalApp()));
	json full = minimalChanges();
	full["description"] = "Smaller cards.";
	full["author"] = "A person";
	full["license"] = "Apache-2.0";
	full["state"] = {{"compact", true}};
	full["assets"] = {{"note.txt", {{"type", "text/plain"}, {"text", "Hello"}}}};
	full["proof"] = {{"scenarios", json::array()}};
	CHECK(accepted(full));
}

TEST_CASE("package format: the schema refuses an unknown key, a move in the delta and an app without its files") {
	json unknown = minimalChanges();
	unknown["runs"] = "anything";
	CHECK_FALSE(accepted(unknown));
	json unknownInBase = minimalChanges();
	unknownInBase["base"]["runs"] = "anything";
	CHECK_FALSE(accepted(unknownInBase));
	json move = minimalChanges();
	move["base"]["delta"].push_back({{"op", "move"}, {"from", "/state/a"}, {"path", "/state/b"}});
	CHECK_FALSE(accepted(move));
	json withoutFiles = minimalApp();
	withoutFiles["base"].erase("files");
	CHECK_FALSE(accepted(withoutFiles));
	json badRelease = minimalChanges();
	badRelease["release"] = "1.0";
	CHECK_FALSE(accepted(badRelease));
	json longName = minimalChanges();
	longName["name"] = std::string(81, 'a');
	CHECK_FALSE(accepted(longName));
	json outside = minimalApp();
	outside["base"]["files"]["../escape.json"] = {{"text", "{}"}};
	CHECK_FALSE(accepted(outside));
}

TEST_CASE("feature manifests: the schema accepts every example's feature.json and refuses what the library does") {
	affresco::cli::Schema schema(schemaOf("feature"));
	json withNeeds;
	int manifests = 0;
	for(const auto& entry : std::filesystem::recursive_directory_iterator(AFFRESCOUI_EXAMPLES_DIRECTORY)) {
		if(entry.path().filename() != "feature.json") continue;
		CAPTURE(entry.path().string());
		std::ifstream file(entry.path());
		const json manifest = json::parse(file);
		CHECK(schema.check(manifest).empty());
		if(manifest.contains("needs")) withNeeds = manifest;
		++manifests;
	}
	CHECK(manifests >= 9);
	REQUIRE(withNeeds.is_object()); // the slide sorter's
	json unknown = withNeeds;
	unknown["runs"] = "anything";
	CHECK_FALSE(schema.check(unknown).empty());
	json badKind = withNeeds;
	badKind["needs"].front()["kind"] = "anything";
	CHECK_FALSE(schema.check(badKind).empty());
	json badVersion = withNeeds;
	badVersion["version"] = 3;
	CHECK_FALSE(schema.check(badVersion).empty());
}

TEST_CASE("package format: a document's tree follows its content, not the order of its keys") {
	const json document =
	    json::parse(R"json({ "state": { "a": 1, "b": [true, "x"] }, "root": { "type": "panel" } })json");
	const json reordered =
	    json::parse(R"json({ "root": { "type": "panel" }, "state": { "b": [true, "x"], "a": 1 } })json");
	const std::string tree = affresco::format::documentTree(document);
	CHECK(tree.starts_with("sha256:"));
	CHECK(tree.size() == 7 + 64);
	CHECK(affresco::format::documentTree(reordered) == tree);
	json changed = document;
	changed["state"]["a"] = 2;
	CHECK(affresco::format::documentTree(changed) != tree);
	CHECK(accepted([&] {
		json package = minimalChanges();
		package["base"]["tree"] = tree;
		return package;
	}()));
}
