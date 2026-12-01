/// @file
/// @brief A history on disk is untrusted input: files written by hand or swapped for others, refs that name what isn't
/// there, and names of revisions out of range. Each is refused with the reason it gives today, names the file, and
/// loads nothing; nothing overflows.

#include "Helpers.hpp"
#include "HistoryFiles.hpp"

#include <affresco/format/Rules.hpp>
#include <affresco/vcs/Repository.hpp>

#include "Sha256.hpp" // modules/vcs/src

#include <doctest/doctest.h>

#include <cctype>
#include <filesystem>
#include <limits>
#include <map>
#include <string>
#include <vector>

#ifndef _WIN32
#include <sys/stat.h>
#endif

using affresco::json;
using affresco::RevisionStatus;
using affresco::test::forgeCommit;
using affresco::test::forgeRefs;
using affresco::test::objectFile;
using affresco::test::permissionsScreen;
using affresco::test::readText;
using affresco::test::TemporaryFolder;
using affresco::test::writeText;
using affresco::vcs::Repository;
using affresco::vcs::detail::sha256;

namespace {

/// @brief Commits a revision, which must apply.
/// @param repository The repository.
/// @param revision The revision.
void commit(Repository& repository, const json& revision) {
	const auto error = repository.commit(revision);
	INFO(error.value_or(""));
	REQUIRE_FALSE(error.has_value());
}

/// @brief Writes a history of three renames in a folder.
/// @param history The folder.
/// @return The ids of main's commits, revision 0 first.
std::vector<std::string> threeRenames(const std::filesystem::path& history) {
	const affresco::format::Rules rules;
	Repository repository(rules, permissionsScreen());
	repository.openHistory(history);
	for(const char* text : {"One", "Two", "Three"})
		commit(repository, {{"author", "studio"}, {"message", text}, {"set", {{"#title/text", text}}}});
	std::vector<std::string> ids;
	for(const affresco::CommitInfo& info : repository.log()) ids.push_back(info.id);
	return ids;
}

/// @brief Opens a history in a new repository, which must refuse it.
/// @param history The folder.
/// @return The error.
std::string refusal(const std::filesystem::path& history) {
	const affresco::format::Rules rules;
	Repository repository(rules, permissionsScreen());
	std::string error;
	try {
		repository.openHistory(history);
	} catch(const affresco::DocumentError& failure) {
		error = failure.what();
	}
	CHECK(repository.head().number == 0); // nothing was loaded
	CHECK(repository.document() == permissionsScreen());
	return error;
}

/// @brief What a revision's name resolves to, or why it doesn't.
/// @param repository The repository.
/// @param name The name.
/// @return "#<number>", or the error.
std::string resolved(const Repository& repository, const json& name) {
	try {
		return "#" + std::to_string(repository.resolve(name).number);
	} catch(const affresco::DocumentError& error) {
		return error.what();
	}
}

} // namespace

TEST_CASE("vcs history untrusted: a commit file holding another commit is refused, and the error names it") {
	const TemporaryFolder folder;
	const std::filesystem::path history = folder.path() / "board.history";
	const std::vector<std::string> ids = threeRenames(history);
	// A whole, valid commit, under another commit's name: only its hash can tell
	writeText(objectFile(history, ids[2]), readText(objectFile(history, ids[1])));
	const std::string error = refusal(history);
	INFO(error);
	CHECK(error.starts_with("AffrescoUI history: " + objectFile(history, ids[2]).string() + ": "));
	CHECK(error.contains("doesn't match its SHA-256"));
}

TEST_CASE("vcs history untrusted: a delta that gives another document than its commit's tree is caught when rebuilt") {
	const TemporaryFolder folder;
	const std::filesystem::path history = folder.path() / "board.history";
	const std::vector<std::string> ids = threeRenames(history);
	// Revision 2's delta writes "Tw0": revision 3 writes the title again, so main's head is still what its tree names
	const std::filesystem::path damaged = objectFile(history, ids[2]);
	json object = json::parse(readText(damaged));
	REQUIRE(object.at("delta").size() == 1);
	REQUIRE(object["delta"][0].at("value") == "Two");
	object["delta"][0]["value"] = "Tw0";
	writeText(damaged, object.dump());

	const affresco::format::Rules rules;
	Repository repository(rules, permissionsScreen());
	REQUIRE(repository.openHistory(history).loaded); // the ids hold, and the head's document is the one its tree names
	CHECK(repository.document().at(json::json_pointer("/root/children/1/text")) == "Three");
	// Revision 2's document is checked the first time it is rebuilt: the forged one is never given
	const std::string why = "commit " + ids[2] + ": its deltas don't give the document its id names";
	CHECK_THROWS_WITH_AS(static_cast<void>(repository.restoreRevision(json(2), "studio")),
	                     doctest::Contains(why.c_str()), affresco::DocumentError);
	CHECK_THROWS_WITH_AS(static_cast<void>(repository.diff(json(1), json(2))), doctest::Contains(why.c_str()),
	                     affresco::DocumentError);
	CHECK(repository.document().at(json::json_pointer("/root/children/1/text")) == "Three");
}

TEST_CASE("vcs history untrusted: refs that name a short or non-hex id are refused") {
	const TemporaryFolder folder;
	const std::filesystem::path history = folder.path() / "board.history";
	const std::vector<std::string> ids = threeRenames(history);
	std::string name;
	SUBCASE("short") { name = ids[3].substr(0, 12); }
	SUBCASE("upper case") {
		name = ids[3];
		for(char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
	}
	SUBCASE("not hex") { name = std::string(64, 'g'); }
	SUBCASE("a path") { name = "../../../../etc/passwd"; }
	CAPTURE(name);
	forgeRefs(history, [&](json& refs) { refs["main"] = name; });
	const std::string error = refusal(history);
	INFO(error);
	CHECK(error.starts_with("AffrescoUI history: " + (history / "refs.json").string() + ": "));
	CHECK(error.contains("main: expected a commit id (64 hex digits)"));
}

TEST_CASE("vcs history untrusted: a pack not named by its hash is refused, and the error names it") {
	const TemporaryFolder folder;
	const std::filesystem::path history = folder.path() / "board.history";
	const std::vector<std::string> ids = threeRenames(history);
	const std::string text = ids[3] + " " + readText(objectFile(history, ids[3])) + "\n";
	const std::string wrong = sha256(text + " ");
	std::filesystem::create_directories(history / "packs");
	writeText(history / "packs" / wrong, text);
	forgeRefs(history, [&](json& refs) { refs["packs"] = {wrong}; });
	const std::string error = refusal(history);
	INFO(error);
	CHECK(error.starts_with("AffrescoUI history: " + (history / "packs" / wrong).string() + ": "));
	CHECK(error.contains("its content doesn't match its SHA-256"));

	forgeRefs(history, [&](json& refs) { refs["packs"] = {"../objects"}; });
	CHECK(refusal(history).contains("packs[0]: expected a pack's name (64 hex digits)"));
}

TEST_CASE("vcs history untrusted: a file larger than 64 MiB is refused before it is read") {
	const TemporaryFolder folder;
	const std::filesystem::path history = folder.path() / "board.history";
	const std::vector<std::string> ids = threeRenames(history);
	const std::filesystem::path large = objectFile(history, ids[2]);
	std::filesystem::resize_file(large, std::uintmax_t{64} * 1024 * 1024 + 1); // sparse: nothing is written
	const std::string error = refusal(history);
	INFO(error);
	CHECK(error.starts_with("AffrescoUI history: " + large.string() + ": is larger than 64 MiB"));
}

#ifndef _WIN32
TEST_CASE("vcs history untrusted: an object that is a link gives only what its id names, and never hangs") {
	const TemporaryFolder folder;
	const std::filesystem::path history = folder.path() / "board.history";
	const std::vector<std::string> ids = threeRenames(history);
	const std::filesystem::path object = objectFile(history, ids[2]);
	const std::filesystem::path elsewhere = folder.path() / "elsewhere";
	SUBCASE("to a file holding something else") {
		writeText(elsewhere, "{\"secret\": 1}");
		std::filesystem::remove(object);
		std::filesystem::create_symlink(elsewhere, object);
		const std::string error = refusal(history);
		INFO(error);
		CHECK(error.starts_with("AffrescoUI history: " + object.string() + ": "));
		CHECK(error.contains("A damaged history is never loaded"));
		CHECK_FALSE(error.contains("secret")); // read, refused, and never shown
		CHECK(readText(elsewhere) == "{\"secret\": 1}"); // untouched
	}
	SUBCASE("to a pipe") {
		REQUIRE(::mkfifo(elsewhere.c_str(), 0600) == 0);
		std::filesystem::remove(object);
		std::filesystem::create_symlink(elsewhere, object);
		const std::string error = refusal(history);
		INFO(error);
		CHECK(error.starts_with("AffrescoUI history: " + object.string() + ": can't be read"));
	}
	SUBCASE("to a folder") {
		std::filesystem::create_directories(elsewhere);
		std::filesystem::remove(object);
		std::filesystem::create_symlink(elsewhere, object);
		CHECK(refusal(history).starts_with("AffrescoUI history: " + object.string() + ": can't be read"));
	}
}
#endif

TEST_CASE("vcs history untrusted: a version 1 history whose document isn't its commit's tree is refused") {
	const TemporaryFolder folder;
	const std::filesystem::path history = folder.path() / "board.history";
	const json original = permissionsScreen();
	json renamed = original;
	renamed["root"]["children"][1]["text"] = "Done";
	const std::string zero = forgeCommit(history, {{"parents", json::array()},
	                                               {"author", "file"},
	                                               {"committer", "file"},
	                                               {"time", "2026-10-18T10:00:00Z"},
	                                               {"proposal", 0},
	                                               {"message", "original"},
	                                               {"patch", json::array()},
	                                               {"document", original}});
	const std::string one =
	    forgeCommit(history, {{"parents", {zero}},
		                      {"author", "studio"},
		                      {"committer", "studio"},
		                      {"time", "2026-10-18T10:01:00Z"},
		                      {"proposal", 0},
		                      {"message", "Rename"},
		                      {"patch", json::parse(R"([{"op": "replace", "path": "#title/text", "value": "Done"}])")},
		                      {"document", renamed}});
	json refs = {{"format", "affrescoui-history"},
	             {"version", 1},
	             {"main", one},
	             {"nextProposal", 1},
	             {"mode", "default"},
	             {"proposals", json::array()},
	             {"grants", json::array()},
	             {"imported", json::array()}};
	refs["checksum"] = sha256(refs.dump());
	writeText(history / "refs.json", refs.dump(2));

	// Revision 1's document file, swapped for another screen: what its commit's tree names isn't there
	const std::string tree = json::parse(readText(objectFile(history, one))).at("tree").get<std::string>();
	json other = renamed;
	other["root"]["children"][1]["text"] = "Forged";
	writeText(objectFile(history, tree), other.dump());
	const std::string error = refusal(history);
	INFO(error);
	CHECK(error.starts_with("AffrescoUI history: " + objectFile(history, tree).string() + ": "));
	CHECK(error.contains("doesn't match its SHA-256"));
}

TEST_CASE("vcs history untrusted: names of revisions out of range are refused with their reason, never overflow") {
	const affresco::format::Rules rules;
	Repository repository(rules, permissionsScreen());
	commit(repository, {{"author", "studio"}, {"message", "m"}, {"set", {{"#title/text", "One"}}}});
	const auto refused = [&](const json& name, const std::string& reason) {
		CAPTURE(name);
		const std::string answer = resolved(repository, name);
		CHECK(answer == "AffrescoUI screen: revision: " + reason);
	};
	refused("HEAD~99999999999999999999", "'HEAD~99999999999999999999': expected a number after '~'");
	refused("HEAD~18446744073709551615", "'HEAD~18446744073709551615' goes back past revision 0");
	refused("HEAD~-1", "'HEAD~-1': expected a number after '~'");
	refused("HEAD~2", "'HEAD~2' goes back past revision 0");
	refused("proposal/99999999999999999999", "no open proposal 'proposal/99999999999999999999'");
	refused("proposal/4294967297", "no open proposal 'proposal/4294967297'");
	refused("proposal/-1", "no open proposal 'proposal/-1'");
	refused("proposal/", "no open proposal 'proposal/'");
	refused(json(-1), "no revision -1 (main is at revision 1)");
	refused(json(std::numeric_limits<long long>::min()),
	        "no revision " + std::to_string(std::numeric_limits<long long>::min()) + " (main is at revision 1)");
	refused(json(std::numeric_limits<long long>::max()),
	        "no revision " + std::to_string(std::numeric_limits<long long>::max()) + " (main is at revision 1)");
	refused(json(1e300), R"(expected a revision number or a commit (an id, "HEAD~1", "main", "proposal/2"))");
	CHECK(resolved(repository, "HEAD~1") == "#0");
	CHECK(resolved(repository, "main~") == "#0");
}

TEST_CASE("vcs history untrusted: a 4-digit prefix two commits share is ambiguous") {
	const affresco::format::Rules rules;
	Repository repository(rules, permissionsScreen());
	// Commits until two ids share their first 4 hex digits (about 300 on average, a few thousand at most)
	std::map<std::string, std::string> seen;
	std::string prefix;
	for(int i = 0; prefix.empty() && i < 5000; ++i) {
		commit(repository, {{"author", "studio"}, {"set", {{"#title/text", "T" + std::to_string(i)}}}});
		const std::string id = repository.head().id;
		if(!seen.emplace(id.substr(0, 4), id).second) prefix = id.substr(0, 4);
	}
	REQUIRE_FALSE(prefix.empty());
	CHECK(resolved(repository, prefix) ==
	      "AffrescoUI screen: revision: '" + prefix + "' is ambiguous: give more of the commit id");
	// Long enough, it names one
	const std::string id = repository.head().id;
	CHECK(resolved(repository, id.substr(0, 12)) == "#" + std::to_string(repository.head().number));
}
