/// @file
/// @brief Unit tests for storing a commit by what changed: main's head kept as section texts (detail::TreeHash) gives
/// the tree sha256(document.dump()) and the delta detail::delta() gives, for every example and a large board; a
/// commit of the live state writes nothing out, one of a node writes out its section only; and a long history stored
/// so reads back from disk the documents it was given.

#include "Helpers.hpp"
#include "HistoryFiles.hpp"

#include <affresco/affresco.hpp>
#include <affresco/core/Log.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/vcs/Repository.hpp>

#include "revisions/Deltas.hpp"     // modules/vcs/src
#include "revisions/StoreCheck.hpp" // modules/vcs/src
#include "revisions/TreeHash.hpp"   // modules/vcs/src
#include "Sha256.hpp"               // modules/vcs/src

#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using affresco::json;
using affresco::RevisionStatus;
using affresco::vcs::Repository;
using affresco::vcs::detail::sha256;
using affresco::vcs::detail::TreeHash;

namespace {

/// @brief A random JSON value, with what dump() must escape.
/// @param random The generator.
/// @param depth How deep it may nest.
/// @return The value.
json randomValue(std::mt19937& random, int depth) {
	static const std::vector<std::string> keys = {"a", "b", "x/y", "t~0", "", "é", "\"q\"\n"};
	switch(random() % (depth > 0 ? 8 : 5)) {
	case 0:
		return nullptr;
	case 1:
		return random() % 2 == 0;
	case 2:
		return std::vector<double>{1.0, -0.0, 2.5, 1e300}[random() % 4];
	case 3:
		return static_cast<int>(random() % 100) - 50;
	case 4:
		return std::vector<std::string>{"", "x", "é", "\x01\t\"\\", "{{a}}"}[random() % 5];
	case 5: {
		json list = json::array();
		for(auto i = static_cast<unsigned>(random() % 4); i > 0; --i) list.push_back(randomValue(random, depth - 1));
		return list;
	}
	default: {
		json object = json::object();
		for(auto i = static_cast<unsigned>(random() % 4); i > 0; --i)
			object[keys[random() % keys.size()]] = randomValue(random, depth - 1);
		return object;
	}
	}
}

/// @brief Changes a value somewhere inside it: a member or item replaced, added or taken out.
/// @param value The value.
/// @param random The generator.
void nudge(json& value, std::mt19937& random) {
	if(!value.is_structured() || value.empty() || random() % 5 == 0) {
		value = randomValue(random, 2);
		return;
	}
	const std::size_t at = random() % value.size();
	switch(random() % 4) {
	case 0: // one more
		if(value.is_object()) value["k" + std::to_string(random() % 1000)] = randomValue(random, 2);
		else value.push_back(randomValue(random, 2));
		return;
	case 1: // one fewer
		if(value.is_object()) value.erase(std::next(value.begin(), static_cast<std::ptrdiff_t>(at)));
		else value.erase(at);
		return;
	default:
		nudge(*std::next(value.begin(), static_cast<std::ptrdiff_t>(at)), random);
	}
}

/// @brief Changes a document as a revision may: inside some of its top-level sections, or a section added, taken out
/// or moved to the end.
/// @param document The document.
/// @param random The generator.
/// @return The sections that may differ now, each once: those changed, and sometimes one that didn't.
std::vector<std::string> changeSections(json& document, std::mt19937& random) {
	std::vector<std::string> sections;
	const auto keyAt = [&](std::size_t at) {
		return std::next(document.begin(), static_cast<std::ptrdiff_t>(at)).key();
	};
	const auto mention = [&sections](const std::string& key) {
		if(std::ranges::find(sections, key) == sections.end()) sections.push_back(key);
	};
	switch(random() % 12) {
	case 0: { // a section added
		const std::string key = "extra \"" + std::to_string(random() % 5) + "\"";
		document[key] = randomValue(random, 2);
		mention(key);
		break;
	}
	case 1: // one taken out
		if(document.size() > 1) {
			const std::string key = keyAt(random() % document.size());
			document.erase(key);
			mention(key);
		}
		break;
	case 2: { // one moved to the end
		const std::string key = keyAt(random() % document.size());
		json value = document[key];
		document.erase(key);
		document[key] = std::move(value);
		mention(key);
		break;
	}
	default:
		for(auto count = 1u + static_cast<unsigned>(random() % 3); count > 0; --count) {
			const std::string key = keyAt(random() % document.size());
			nudge(document[key], random);
			mention(key);
		}
	}
	if(random() % 4 == 0) mention(keyAt(random() % document.size())); // told of one more than changed
	return sections;
}

/// @brief Checks 300 random changes of a document: the tree worked out from the sections kept is the tree of its
/// text, and the delta of those sections is the whole delta.
/// @param document The document to start from.
/// @param seed The seed.
void checkChanges(json document, std::uint32_t seed) {
	std::mt19937 random(seed); // NOLINT(bugprone-random-generator-seed): fixed, so a failure reproduces
	TreeHash kept;
	std::string tree = kept.fill(document);
	REQUIRE(tree == sha256(document.dump()));
	for(int i = 0; i < 300; ++i) {
		CAPTURE(i);
		json next = document;
		const std::vector<std::string> sections = changeSections(next, random);
		std::optional<std::string> worked = kept.update(tree, next, sections);
		if(!worked) worked = kept.fill(next); // a section added, taken out or moved: in full
		REQUIRE(*worked == sha256(next.dump()));
		REQUIRE(affresco::vcs::detail::delta(document, next, sections) == affresco::vcs::detail::delta(document, next));
		document = std::move(next);
		tree = *worked;
	}
}

/// @brief The document of an example app, as the Launcher opens it (its parts, models and seed records in).
/// @param folder The app's folder.
/// @return The document.
json appDocument(const std::filesystem::path& folder) {
	return json::parse(affresco::Screen::fromApp(folder, {}, affresco::Screen::History::InMemory).documentJson());
}

/// @brief The Kanban template with as many cards, as the bench makes it (tests/perf/screens.cpp, kanbanWithCards()).
/// @param cards How many.
/// @return The document.
json kanbanWithCards(std::size_t cards) {
	json document = appDocument(std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "flow" / "json");
	json& seed = document["models"]["issues"]["seed"];
	std::vector<json> originals;
	for(const json& card : seed)
		if(card["board"] == "launch") originals.push_back(card);
	REQUIRE_FALSE(originals.empty());
	for(auto count = originals.size(); count < cards; ++count) {
		json card = originals[count % originals.size()];
		card["id"] = card["ref"] = "FLO-P" + std::to_string(count);
		card["status"] = count % 4;
		card["order"] = count;
		seed.push_back(std::move(card));
	}
	return document;
}

/// @brief A screen with a logo, a list of labels and a live state, that "studio" may change.
/// @return The document.
json logoScreen() {
	return json::parse(R"({
		"format": "affrescoui-screen", "version": 2,
		"permissions": { "allow": ["studio"], "reviewers": ["studio"] },
		"state": { "count": 0 },
		"root": { "type": "column", "id": "main", "children": [
			{ "type": "label", "id": "logo", "text": "AffrescoUI" },
			{ "type": "column", "id": "list", "children": [] }
		] },
		"templates": { "row": { "type": "label", "text": "{{item}}" } }
	})");
}

/// @brief Collects the errors logged while it lives, and turns verify mode on for the repositories made meanwhile.
class Errors {
public:
	Errors() {
		affresco::test::verifyNextRuntimes(true);
		affresco::setLogSink([this](affresco::LogLevel level, std::string_view message) {
			if(level == affresco::LogLevel::Error) errors_.emplace_back(message);
		});
	}
	Errors(const Errors&) = delete;
	Errors& operator=(const Errors&) = delete;
	~Errors() {
		affresco::setLogSink(nullptr);
		affresco::test::verifyNextRuntimes(false);
	}
	/// @brief The errors logged so far.
	[[nodiscard]] const std::vector<std::string>& errors() const noexcept { return errors_; }

private:
	std::vector<std::string> errors_; ///< The errors, in order.
};

/// @brief Submits a revision by "studio" that must land.
/// @param repository The repository.
/// @param revision The revision, without its author.
void land(Repository& repository, json revision) {
	revision["author"] = "studio";
	const affresco::RevisionResult result = repository.submit(revision);
	INFO(result.error);
	REQUIRE(result.status == RevisionStatus::Applied);
}

} // namespace

TEST_CASE("vcs store: the tree and delta by sections are the whole ones, for every example") {
	std::uint32_t seed = 1;
	for(const auto& entry : std::filesystem::directory_iterator(AFFRESCOUI_EXAMPLES_DIRECTORY)) {
		const std::filesystem::path folder = entry.path() / "json";
		if(!std::filesystem::exists(folder / "app.json")) continue;
		CAPTURE(folder.string());
		checkChanges(appDocument(folder), seed++);
	}
	CHECK(seed > 5u); // the examples were found
}

TEST_CASE("vcs store: the tree and delta by sections are the whole ones, for a board of 400 cards") {
	checkChanges(kanbanWithCards(400), 400);
}

TEST_CASE("vcs store: what is kept is used only for the document it was made from, and only up to its size") {
	TreeHash kept;
	json document = logoScreen();
	const std::string tree = kept.fill(document);
	document["root"]["children"][0]["text"] = "changed";
	CHECK_FALSE(kept.update("another tree", document, std::vector<std::string>{"root"}));
	CHECK_FALSE(kept.update(tree, document, std::vector<std::string>{"no such section"}));
	CHECK_FALSE(kept.update(tree, document, std::vector<std::string>{}));
	CHECK(kept.tree() == tree); // none of those changed it
	CHECK(kept.update(tree, document, std::vector<std::string>{"root"}) == sha256(document.dump()));

	document["large"] = std::string(TreeHash::largestKept, 'x');
	CHECK(kept.fill(document) == sha256(document.dump()));
	CHECK(kept.tree().empty()); // too large to keep
}

TEST_CASE("vcs store: a commit of the live state writes nothing out, one of a node only its section") {
	const Errors errors;
	const affresco::format::Rules rules;
	Repository repository(rules, logoScreen());
	land(repository, {{"set", {{"#logo/text", "first"}}}}); // the first commit on main keeps the head by sections
	CHECK(affresco::vcs::testing::lastStore().serialized == repository.document().dump().size());

	land(repository, {{"set", {{"#logo/text", "second"}}}});
	const std::size_t root = (",\"root\":" + repository.document()["root"].dump()).size();
	CHECK(affresco::vcs::testing::lastStore().serialized == root);
	CHECK(affresco::vcs::testing::lastStore().hashed < repository.document().dump().size());

	const std::string head = repository.head().id;
	land(repository, {{"set", {{"/state/count", 1}}}});
	CHECK(repository.head().id != head);
	CHECK(affresco::vcs::testing::lastStore().serialized == 0);
	CHECK(affresco::vcs::testing::lastStore().hashed == 0);
	CHECK(repository.diff("HEAD~1", "HEAD") == json::array());
	CHECK(errors.errors().empty());
}

TEST_CASE("vcs store: 200 commits stored by sections read back from disk as the documents they were given") {
	const affresco::test::TemporaryFolder folder;
	const affresco::format::Rules rules;
	std::vector<json> documents; // documents[n]: revision n's
	std::string head;
	{
		const Errors errors;
		Repository repository(rules, logoScreen());
		REQUIRE_FALSE(repository.openHistory(folder.path() / "history").loaded);
		documents.push_back(repository.document());
		std::mt19937 random(200); // NOLINT(bugprone-random-generator-seed): fixed, so a failure reproduces
		int rows = 0;
		for(int n = 1; n <= 200; ++n) {
			CAPTURE(n);
			const std::string text = "text " + std::to_string(n);
			switch(random() % 6) {
			case 0: // the live state only
				land(repository, {{"set", {{"/state/count", n}}}});
				break;
			case 1: // a node and the live state
				land(repository, {{"set", {{"#logo/text", text}, {"/state/count", n}}}});
				break;
			case 2: // a row more
				land(repository, {{"patch",
				                   {{{"op", "add"},
				                     {"path", "#list/children/-"},
				                     {"value", {{"type", "label"}, {"text", text}}}}}}});
				++rows;
				break;
			case 3: // a row fewer, if any
				if(rows > 0) {
					land(repository, {{"patch", {{{"op", "remove"}, {"path", "#list/children/0"}}}}});
					--rows;
				} else {
					land(repository, {{"set", {{"#logo/text", text}}}});
				}
				break;
			case 4: // another section
				land(repository, {{"set", {{"/templates/row/text", text}}}});
				break;
			default: { // the undo of the head, where it has one
				json undo;
				try {
					undo = repository.undoRevision(repository.head().number, "studio");
				} catch(const affresco::DocumentError&) {
					undo = {{"set", {{"#logo/text", text}}}};
				}
				land(repository, undo);
				break;
			}
			}
			documents.push_back(repository.document());
		}
		head = repository.head().id;
		CHECK(errors.errors().empty());
	}

	Repository reopened(rules, logoScreen());
	REQUIRE(reopened.openHistory(folder.path() / "history").loaded); // every tree checked against its document
	CHECK(reopened.head().id == head);
	CHECK(reopened.document() == documents.back());
	CHECK(reopened.diff(0, "HEAD") == json::diff(documents.front(), documents.back()));
	for(std::size_t n = 1; n < documents.size(); ++n) {
		CAPTURE(n);
		REQUIRE(reopened.diff(static_cast<int>(n - 1), static_cast<int>(n)) ==
		        json::diff(documents[n - 1], documents[n]));
	}
}
