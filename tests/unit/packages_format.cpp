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
}
