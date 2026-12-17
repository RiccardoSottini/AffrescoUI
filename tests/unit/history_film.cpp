/// @file
/// The history film's version control (VERSION_CONTROL.md, "The history film"): the document at each commit of main,
/// and a past commit shown live with the state as it was then, which commits nothing, runs nothing and tells no peer.
///
/// The Changes window's strip, which plays the film, is tested with a window (window/history_film.cpp).

#include "Headless.hpp"
#include "Helpers.hpp"
#include "HistoryFiles.hpp"
#include "LispApp.hpp"

#include <affresco/affresco.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/lisp/Document.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <string>
#include <vector>

using affresco::json;
using affresco::RevisionStatus;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::test::MemoryChannel;
using affresco::test::permissionsScreen;
using affresco::test::readText;
using affresco::test::TemporaryFolder;
using affresco::vcs::Repository;

namespace {

/// More commits than a snapshot holds (64): documentAt() rebuilds from a snapshot, then from the start.
constexpr int commits = 70;

/// Submits a revision that must apply.
/// @param repository The history.
/// @param revision The revision.
void apply(Repository& repository, const json& revision) {
	const affresco::RevisionResult result = repository.submit(revision);
	INFO(result.error);
	REQUIRE(result.status == RevisionStatus::Applied);
}

/// Checks documentAt() at every commit of main against the document main showed while that commit was its head.
/// @param repository The history.
/// @param shown The documents, by revision number.
void checkEvery(const Repository& repository, const std::vector<json>& shown) {
	const std::vector<affresco::CommitInfo> log = repository.log();
	REQUIRE(log.size() == shown.size());
	for(const affresco::CommitInfo& commit : log) {
		CAPTURE(commit.number);
		const std::optional<json> at = repository.documentAt(commit.id);
		REQUIRE(at.has_value());
		CHECK(at.value_or(json()) == shown.at(static_cast<std::size_t>(commit.number)));
	}
}

/// A program whose title is a definition of its own, which each commit rewrites.
constexpr const char* kProgram = R"lisp((def title "The title." "Hello")

(defscreen main :state {:n 1}
  (column#list (label#title :text ~title)))
)lisp";

/// A screen with a count kept on disk and an action that counts, where the studio commits and reviews and the agent
/// may change `#board` only.
/// @return The document.
json countingScreen() {
	json document = permissionsScreen();
	document["persist"] = {"state.count"};
	document["state"]["runs"] = 0;
	document["actions"] = {{"count", json::array({{{"set", "state.count"}, {"to", "{{state.count + 1}}"}}})}};
	return document;
}

/// A screen on a headless window, with three commits by the studio: "One", "Two" (whose run step counts its runs,
/// accepted by the person) and "Three"; and a peer, the agent, connected.
struct Film {
	/// Builds it.
	/// @param folder Where the state file is.
	explicit Film(const TemporaryFolder& folder)
	    : window(createHeadlessWindow(400, 300, clock)), screen(affresco::Screen::fromString(countingScreen().dump())),
	      stateFile(folder.path() / "app.state.json") {
		screen.setStateFile(stateFile);
		screen.build(*window);
		screen.connect(peer, "agent");
		one = commit(R"({"author": "studio", "message": "One", "set": {"#title/text": "One"}})");
		const affresco::RevisionResult proposed = screen.submitRevision(
		    R"({"author": "studio", "message": "Two", "set": {"#title/text": "Two"},
		        "run": [{"set": "state.runs", "to": "{{state.runs + 1}}"}]})");
		REQUIRE(proposed.status == RevisionStatus::Proposed); // run steps: the person accepts
		std::string error;
		REQUIRE(screen.acceptProposal(proposed.proposal, proposed.commit, &error));
		two = screen.versions().head().id;
		three = commit(R"({"author": "studio", "message": "Three", "set": {"#title/text": "Three"}})");
		window->render();
	}

	/// Submits a revision that must apply.
	/// @param revision The revision.
	/// @return Its commit.
	std::string commit(const char* revision) {
		const affresco::RevisionResult result = screen.submitRevision(revision);
		INFO(result.error);
		REQUIRE(result.status == RevisionStatus::Applied);
		return result.commit;
	}

	/// The title the screen shows.
	/// @return Its text.
	[[nodiscard]] std::string title() {
		return screen.versions().document().at(json::json_pointer("/root/children/1/text")).get<std::string>();
	}

	/// A key of the live state.
	/// @param key Its name.
	/// @return Its value.
	[[nodiscard]] json state(const char* key) const { return json::parse(screen.stateJson())[key]; }

	ManualClock clock;                        ///< The window's clock.
	MemoryChannel peer;                       ///< The agent, connected (it outlives the screen's session).
	MemoryChannel reviewer;                   ///< A reviewer, for a test that connects one (it outlives it too).
	std::unique_ptr<affresco::Window> window; ///< The window.
	affresco::Screen screen;                  ///< The app.
	std::filesystem::path stateFile;          ///< Where "persist" keeps the count.
	std::string one;                          ///< The first commit.
	std::string two;                          ///< The commit with a run step.
	std::string three;                        ///< The head.
};

} // namespace

TEST_CASE("history film: the document at every commit of a long history is the one main showed then") {
	const affresco::format::Rules rules;
	Repository repository(rules, permissionsScreen());
	std::vector<json> shown{repository.document()};
	for(int i = 1; i <= commits; ++i) {
		json set = {{"#title/text", "Title " + std::to_string(i)}};
		if(i % 3 == 0) set["#board/color"] = i % 2 == 0 ? "#00ff00" : "#0000ff";
		apply(repository, {{"author", "studio"}, {"message", "Step " + std::to_string(i)}, {"set", set}});
		shown.push_back(repository.document());
	}
	checkEvery(repository, shown);

	// Every name of a commit on main: HEAD, HEAD~n, a prefix
	CHECK(repository.documentAt("HEAD").value_or(json()) == shown.back());
	CHECK(repository.documentAt("HEAD~5").value_or(json()) == shown[commits - 5]);
	CHECK(repository.documentAt(repository.log()[7].id.substr(0, 12)).value_or(json()) == shown[7]);
	CHECK_FALSE(repository.documentAt("0000000"));
	CHECK_FALSE(repository.documentAt(""));
	CHECK_FALSE(repository.documentAt(std::string(200, 'a')));

	// A proposal's commits are not on main: the film shows main only
	const affresco::RevisionResult proposed =
	    repository.submit({{"author", "agent"}, {"message", "Theirs"}, {"set", {{"#title/text", "Theirs"}}}});
	REQUIRE(proposed.status == RevisionStatus::Proposed);
	CHECK_FALSE(repository.documentAt(proposed.commit));
	CHECK_FALSE(repository.documentAt("proposal/" + std::to_string(proposed.proposal)));
	CHECK_FALSE(repository.previewCommit(proposed.commit));

	CHECK(repository.document() == shown.back()); // read-only
	CHECK(repository.log().size() == shown.size());
}

TEST_CASE("history film: the document at every commit of a program is what the program built then") {
	const affresco::format::Rules rules;
	Repository repository(rules, affresco::lisp::sourceDocument(kProgram, "app.lisp"));
	std::vector<json> shown{repository.document()};
	for(int i = 1; i <= commits; ++i) {
		const std::string title = "Title " + std::to_string(i);
		apply(repository, {{"author", "studio"},
		                   {"message", title},
		                   {"set", {{"/program/app.lisp/title", R"((def title "The title." ")" + title + R"("))"}}}});
		shown.push_back(repository.document());
	}
	REQUIRE(shown.back().dump().contains("Title 70")); // the program built it: its label shows the definition
	checkEvery(repository, shown);

	// Shown live, it is the program's document too, with today's state; ending it shows main again
	REQUIRE(repository.previewCommit("HEAD~30"));
	CHECK(repository.document() == shown[commits - 30]);
	CHECK(repository.state()["n"] == 1);
	repository.endPreview();
	CHECK(repository.document() == shown.back());
}

TEST_CASE("history film: a past commit shown changes no commit, no file and no run, and no peer hears of it") {
	const TemporaryFolder folder;
	Film film(folder);
	CHECK(film.state("runs") == 1); // the commit's run step ran once, when it landed
	film.screen.runAction("count", film.window->root());
	film.window->render();
	REQUIRE(film.state("count") == 1);
	const std::string saved = readText(film.stateFile);
	REQUIRE(saved.contains("\"/count\""));
	const std::string head = film.screen.versions().head().id;
	const std::size_t length = film.screen.versions().log().size();
	film.peer.sent.clear();

	REQUIRE(film.screen.previewCommit(film.one));
	CHECK(film.screen.previewedCommit() == film.one);
	CHECK(film.screen.previewedProposal() == std::nullopt);
	CHECK(film.title() == "One");
	CHECK(film.state("count") == 1); // today's state
	CHECK(film.screen.previewCommit(film.one)); // shown already: nothing changes

	// The person may use the past app; what they change is gone when it ends, and never written to disk
	film.screen.runAction("count", film.window->root());
	film.window->render();
	CHECK(film.state("count") == 2);
	CHECK(readText(film.stateFile) == saved);

	// Moving to the commit with a run step doesn't run it again
	REQUIRE(film.screen.previewCommit(film.two));
	film.window->render();
	CHECK(film.title() == "Two");
	CHECK(film.state("runs") == 1);
	CHECK(film.state("count") == 2);

	film.screen.endCommitPreview();
	film.window->render();
	CHECK(film.screen.previewedCommit() == std::nullopt);
	CHECK(film.title() == "Three");
	CHECK(film.state("count") == 1);
	CHECK(film.state("runs") == 1);
	CHECK(film.screen.versions().head().id == head);
	CHECK(film.screen.versions().log().size() == length);
	CHECK(readText(film.stateFile) == saved);
	CHECK(film.peer.sent.empty());
	film.screen.endCommitPreview(); // nothing shown: nothing happens
	CHECK(film.title() == "Three");
}

TEST_CASE("history film: a peer's landing, endPreview() and a proposal's preview each end it; a peer's endPreview not") {
	const TemporaryFolder folder;
	Film film(folder);

	SUBCASE("a peer's commit lands on main, and the app shows main with it") {
		REQUIRE(film.screen.previewCommit(film.one));
		film.peer.receive(R"({"type": "revision", "id": 1, "set": {"#board/color": "#123456"}})");
		film.window->render();
		CHECK(film.screen.previewedCommit() == std::nullopt);
		CHECK(film.title() == "Three");
		CHECK(film.screen.versions().document().at(json::json_pointer("/root/children/0/color")) == "#123456");
	}
	SUBCASE("endPreview(), the host's") {
		REQUIRE(film.screen.previewCommit(film.two));
		film.screen.endPreview();
		CHECK(film.screen.previewedCommit() == std::nullopt);
		CHECK(film.title() == "Three");
	}
	SUBCASE("a proposal's preview") {
		const affresco::RevisionResult proposed =
		    film.screen.submitRevision(R"({"author": "agent", "message": "Theirs", "set": {"#title/text": "Theirs"}})");
		REQUIRE(proposed.status == RevisionStatus::Proposed);
		REQUIRE(film.screen.previewCommit(film.one));
		REQUIRE(film.screen.previewProposal(proposed.proposal));
		CHECK(film.screen.previewedCommit() == std::nullopt);
		CHECK(film.title() == "Theirs");
		film.screen.endPreview();
		CHECK(film.title() == "Three");
	}
	SUBCASE("a reviewer peer's endPreview ends a proposal's preview only: the film is the person's") {
		film.screen.connect(film.reviewer, "studio");
		REQUIRE(film.screen.previewCommit(film.one));
		film.reviewer.receive(R"({"type": "endPreview", "id": 1})");
		CHECK(film.screen.previewedCommit() == film.one);
		CHECK(film.title() == "One");
	}
}

// Before, a past commit's program ran as whoever last wrote each definition on main's head: an agent's definition that
// the person had since rewritten ran, shown again, with the person's authority
TEST_CASE("history film: a past commit's definitions run as whoever wrote them then, not as today's authors") {
	lispapp::App app(R"lisp(
(defn save "" [] (call "hit"))
(defcommand a "" :title "A" [] (save))
(defkey "ctrl+a" a)
(defscreen main :state {:n 0} (panel#root))
)lisp");
	app.write("save", R"lisp((defn save "The agent's." [] (call "hit")))lisp");
	const std::string agents = app.repository.head().id;
	app.write("save", R"lisp((defn save "The person's." [] (call "hit")))lisp", "user");
	app.press(affresco::Key::A);
	REQUIRE(app.hits == 1); // today's definition is the person's

	REQUIRE(app.repository.previewCommit(agents));
	app.settle();
	CHECK(app.repository.programAuthors()["app.lisp"]["save"] == "agent/x");
	app.press(affresco::Key::A);
	CHECK(app.hits == 1); // the agent's definition, shown again, is still the agent's
	CHECK(app.reported("agent/x"));

	app.repository.endPreview();
	app.settle();
	CHECK(app.repository.programAuthors()["app.lisp"]["save"] == "user");
	app.press(affresco::Key::A);
	CHECK(app.hits == 2);
}

// Before, a past commit's control steps ran from timers and handlers that fire by themselves, as they do on main: the
// past app wasn't sandboxed as a proposal's preview is
TEST_CASE("history film: in a past commit, control steps run only from the person's input, as in a proposal's") {
	lispapp::App app(R"lisp(
(defn save "" [] (call "hit"))
(defn start "" [] (after 10 save))
(defcommand a "" :title "A" [] (save))
(defcommand b "" :title "B" [] (start))
(defkey "ctrl+a" a)
(defkey "ctrl+b" b)
(defscreen main :state {:n 0} (panel#root))
)lisp");
	app.write("main", R"lisp((defscreen main :state {:n 1} (panel#root)))lisp", "user");
	app.press(affresco::Key::B);
	REQUIRE(app.repository.previewCommit("HEAD~1"));
	app.wait(50);
	CHECK(app.hits == 0); // the timer the person started fires by itself in the past version
	CHECK(app.reported("while a past version is shown"));

	app.press(affresco::Key::A);
	CHECK(app.hits == 1); // the person's own press still runs

	app.repository.endPreview();
	app.press(affresco::Key::B);
	app.wait(50);
	CHECK(app.hits == 2);
}

TEST_CASE("history film: a past commit shows the live state as it was then, and a restore brings it back") {
	affresco::Screen screen = affresco::Screen::fromString(R"json({
		"format": "affrescoui-screen", "version": 2,
		"state": { "lanes": ["Backlog", "Done"], "color": "grey", "mine": 0 },
		"root": { "id": "root" } })json");
	const auto submit = [&](const json& patch) {
		const affresco::RevisionResult result =
		    screen.versions().submit({{"author", "studio"}, {"message", "A change"}, {"patch", patch}});
		INFO(result.error);
		REQUIRE(result.status == RevisionStatus::Applied);
	};
	const auto state = [&] { return json::parse(screen.stateJson()); };
	submit(json::array({{{"op", "add"}, {"path", "/state/lanes/-"}, {"value", "Archived"}}}));
	submit(json::array({{{"op", "replace"}, {"path", "/state/color"}, {"value", "blue"}}}));
	std::vector<std::string> ids;
	for(const affresco::CommitInfo& commit : screen.versions().log()) ids.push_back(commit.id);
	REQUIRE(ids.size() == 3);
	screen.versions().state()["mine"] = 5; // the person's own change since, not a commit's

	REQUIRE(screen.previewCommit(ids[0])); // before both: the lane and the colour undone
	CHECK(state()["lanes"] == json::array({"Backlog", "Done"}));
	CHECK(state()["color"] == "grey");
	CHECK(state()["mine"] == 5);
	REQUIRE(screen.previewCommit(ids[1]));
	CHECK(state()["lanes"] == json::array({"Backlog", "Done", "Archived"}));
	CHECK(state()["color"] == "grey");
	screen.versions().state()["mine"] = 6; // changed while the past is shown: it stays from commit to commit
	REQUIRE(screen.previewCommit(ids[2]));
	CHECK(state()["color"] == "blue");
	CHECK(state()["mine"] == 6);
	screen.endCommitPreview(); // today's again, the change made meanwhile dropped
	CHECK(state()["lanes"] == json::array({"Backlog", "Done", "Archived"}));
	CHECK(state()["color"] == "blue");
	CHECK(state()["mine"] == 5);

	// Restoring the first commit brings its state back too; the person's own part stays as it is
	submit(screen.versions().restoreRevision(json(ids[0]), "studio")["patch"]);
	CHECK(state()["lanes"] == json::array({"Backlog", "Done"}));
	CHECK(state()["color"] == "grey");
	CHECK(state()["mine"] == 5);
	CHECK_THROWS_AS((void)screen.versions().restoreRevision(json(ids[0]), "studio"), affresco::DocumentError);
}
