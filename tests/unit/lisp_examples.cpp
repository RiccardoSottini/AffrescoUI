/// @file
/// Every example is an app written in Lisp, in its lisp folder, that loads; what the folder holds, where its assets are,
/// and what an agent's change to its program must pass.

#include <affresco/affresco.hpp>
#include <affresco/format/App.hpp>
#include <affresco/notation/Notation.hpp>

#include "HistoryFiles.hpp" // TemporaryFolder

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

using affresco::Screen;

TEST_CASE("lisp examples: every example is an app, written as a program, that loads") {
	const std::filesystem::path examples = AFFRESCOUI_EXAMPLES_DIRECTORY;
	int programs = 0;
	for(const auto& entry : std::filesystem::directory_iterator(examples)) {
		if(!std::filesystem::is_regular_file(entry.path() / "lisp" / "app.lisp")) continue;
		CAPTURE(entry.path().filename().string());
		Screen written = Screen::fromApp(entry.path() / "lisp", {}, Screen::History::InMemory);
		REQUIRE(written.app() != nullptr);
		CHECK(written.app()->entry.ends_with(".lisp"));
		CHECK(written.versions().sourceDocument().contains("program"));
		++programs;
	}
	CHECK(programs >= 13);
}

TEST_CASE("lisp examples: a lisp folder holds Lisp, but for scenarios and a signed catalogue") {
	const std::filesystem::path examples = AFFRESCOUI_EXAMPLES_DIRECTORY;
	int documents = 0;
	for(const auto& example : std::filesystem::directory_iterator(examples)) {
		if(!std::filesystem::is_directory(example.path() / "lisp")) continue;
		for(const auto& file : std::filesystem::recursive_directory_iterator(example.path() / "lisp")) {
			if(!file.is_regular_file() || file.path().extension() != ".json") {
				documents += file.is_regular_file() ? 1 : 0;
				continue;
			}
			CAPTURE(file.path().string());
			const std::string relative = file.path().lexically_relative(example.path() / "lisp").generic_string();
			CHECK((relative.ends_with(".scenarios.json") || relative.starts_with("catalog/")));
		}
	}
	CHECK(documents > 100);
}

TEST_CASE("lisp examples: a file found by its name is the Lisp one, and a JSON one only where it is alone") {
	namespace notation = affresco::notation;
	const affresco::test::TemporaryFolder folder;
	const std::filesystem::path before = folder.path() / "before", both = folder.path() / "both";
	for(const std::filesystem::path& place : {before, both}) {
		std::filesystem::create_directories(place);
		std::ofstream(place / "feature.json") << "{}";
	}
	std::ofstream(both / "feature.lisp") << "{}";
	CHECK(notation::namedDocument(before, "feature").filename() == "feature.json"); // so its refusal names it
	CHECK(notation::namedDocument(both, "feature").filename() == "feature.lisp");
	CHECK(notation::namedDocument(both, "missing").filename() == "missing.lisp"); // the problem names what was looked for
	CHECK(notation::isNamedDocument("a/app.lisp", "app"));
	CHECK(notation::isNamedDocument("a/app.json", "app"));
	CHECK_FALSE(notation::isNamedDocument("a/app.txt", "app"));
	CHECK_FALSE(notation::isNamedDocument("a/myapp.lisp", "app"));
}

TEST_CASE("lisp examples: an example's assets are beside its lisp folder, which holds documents only") {
	const std::filesystem::path examples = AFFRESCOUI_EXAMPLES_DIRECTORY;
	int assets = 0;
	for(const auto& example : std::filesystem::directory_iterator(examples)) {
		if(!std::filesystem::is_directory(example.path() / "lisp")) continue;
		assets += std::filesystem::is_directory(example.path() / "assets") ? 1 : 0;
		for(const auto& file : std::filesystem::recursive_directory_iterator(example.path() / "lisp")) {
			const std::string extension = file.path().extension().string();
			CAPTURE(file.path().string());
			// Documents and an app's scripts, the catalogue's line-ending rule, and the small files a
			// scenario chooses (fixtures/, which a scenario may only name under its own folder): no picture or
			// sound
			CHECK((!file.is_regular_file() || extension == ".json" || extension == ".lisp" || extension == ".py" ||
			       file.path().filename() == ".gitattributes" ||
			       file.path().parent_path().filename() == "fixtures"));
		}
	}
	CHECK(assets >= 5);
}

TEST_CASE("lisp examples: only a json or a lisp folder reads the assets folder beside it") {
	const std::filesystem::path assets = std::filesystem::absolute("/a/flow/assets"); // on Windows, with its drive
	CHECK(affresco::format::notationAssets("/a/flow/json") == assets);
	CHECK(affresco::format::notationAssets("/a/flow/lisp/") == assets);
	CHECK(affresco::format::notationAssets("/a/flow/json/.") == assets);
	CHECK(affresco::format::notationAssets("/a/flow").empty());
	CHECK(affresco::format::notationAssets("").empty());
	CHECK(affresco::format::notationAssets("/a/flow/parts").empty());
}

namespace {

/// A name as a JSON Pointer's segment: "~" as "~0", "/" as "~1".
/// @param name The name.
/// @return The segment.
std::string segment(const std::string& name) {
	std::string escaped;
	for(const char c : name) escaped += c == '~' ? std::string("~0") : c == '/' ? std::string("~1") : std::string(1, c);
	return escaped;
}

} // namespace

// Apps' ask rules name /actions: an agent's change to a function or a command is under /program, so in acceptEdits it
// was applied unreviewed
TEST_CASE("lisp examples attack: an agent's change to an app's program is reviewed, as its actions were, in any mode") {
	const std::filesystem::path examples = AFFRESCOUI_EXAMPLES_DIRECTORY;
	int programs = 0;
	for(const auto& entry : std::filesystem::directory_iterator(examples)) {
		if(!std::filesystem::is_regular_file(entry.path() / "lisp" / "app.lisp")) continue;
		CAPTURE(entry.path().filename().string());
		Screen screen = Screen::fromApp(entry.path() / "lisp", {}, Screen::History::InMemory);
		const affresco::json source = screen.versions().sourceDocument();
		if(!source.contains("program")) continue;
		// An app with no permissions (Sign in) lets every change apply
		if(!affresco::json::parse(screen.documentJson()).contains("permissions")) continue;
		// A function of the app's own program: what builds a part of the tree is judged by what it builds
		auto file = source["program"].end();
		affresco::json::const_iterator definition;
		for(auto at = source["program"].begin(); at != source["program"].end() && file == source["program"].end(); ++at)
			for(auto text = at->begin(); text != at->end(); ++text)
				if(!at.key().starts_with("../") &&
				   (text->get<std::string>().contains("\n(defn ") || text->get<std::string>().starts_with("(defn "))) {
					file = at;
					definition = text;
					break;
				}
		if(file == source["program"].end()) continue;
		screen.versions().setMode(affresco::Mode::AcceptEdits);
		const affresco::json revision = {{"author", "agent/x"},
		                                 {"message", "m"},
		                                 {"set",
		                                  {{"/program/" + segment(file.key()) + "/" + segment(definition.key()),
		                                    ";; changed\n" + definition->get<std::string>()}}}};
		const affresco::RevisionResult result = screen.submitRevision(revision.dump());
		CAPTURE(result.error);
		CHECK(result.status != affresco::RevisionStatus::Applied);
		++programs;
	}
	CHECK(programs >= 11);
}
