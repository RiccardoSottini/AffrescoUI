/// @file
/// @brief What a proposal, a reviewer's decision, a peer's run and a grant update: the labels that read the review
/// globals and the `runs`, `runGrants` and `peers` variables show each change, through a partial update (never a full
/// one), and verify mode (a full pass after every partial update) finds no difference.

#include "CommandBoard.hpp"
#include "Helpers.hpp"

#include <affresco/Screen.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <string>

using commandboard::Board;
using commandboard::json;
using commandboard::shownTexts;

namespace {

/// @brief A board whose labels read every review global, the runs, the grants and the peers, one of them shown by a
/// `when`.
constexpr const char* reviewBoard = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"state": { "cards": [ { "id": "c1", "title": "Write", "column": "todo" } ], "note": "" },
	"permissions": { "allow": ["studio"], "reviewers": ["studio"], "run": { "allow": ["agent(moveCard)"] } },
	"actions": {
		"moveCard": { "title": "Move card", "arguments": { "card": { "type": "string" }, "to": { "type": "string" } },
			"do": [{ "set": "state.cards", "to": "{{map(state.cards, it.id == card ? merge(it, { column: to }) : it)}}" }] },
		"addCard": { "title": "Add card", "arguments": { "title": { "type": "string" } },
			"do": [{ "push": "state.cards", "value": { "id": "new", "title": "{{title}}", "column": "todo" } }] }
	},
	"root": { "type": "column", "children": [
		{ "type": "label", "id": "proposals", "text": "proposals {{join(map(proposals, it.message), ',')}}" },
		{ "type": "label", "id": "history", "text": "history {{length(history)}}" },
		{ "type": "label", "id": "revision", "text": "revision {{revision.number}}" },
		{ "type": "label", "id": "preview", "text": "preview {{preview == null ? 'none' : preview}}" },
		{ "type": "label", "id": "mode", "text": "mode {{mode}}" },
		{ "type": "label", "id": "runs", "text": "runs {{join(map(runs, it.command + ':' + it.state), ',')}}" },
		{ "type": "label", "id": "grants", "text": "grants {{join(map(runGrants, it.rule), ',')}}" },
		{ "type": "label", "id": "peers", "text": "peers {{length(peers)}}" },
		{ "type": "label", "id": "waiting", "when": "{{length(runs) > 0 && runs[length(runs) - 1].state == 'waiting'}}",
		  "text": "a run waits" },
		{ "type": "label", "id": "cards", "text": "cards {{length(state.cards)}}" }
	] }
})json";

/// @brief The review board, built with verify mode on or off.
struct ReviewBoard {
	bool verify;                         ///< Verify mode, as the runtime started.
	affresco::test::MemoryChannel third; ///< A peer connected later; outlives the screen.
	Board board;                         ///< The board, an agent and a reviewer connected.

	/// @brief Builds it.
	/// @param checked Whether every partial update is checked against a full one.
	explicit ReviewBoard(bool checked) : verify(start(checked)), board(false, reviewBoard) {
		affresco::test::verifyNextRuntimes(false);
	}

	/// @brief Turns verify mode on or off for the runtime made next.
	/// @param on Whether it is on.
	/// @return @p on.
	static bool start(bool on) {
		affresco::test::verifyNextRuntimes(on);
		return on;
	}
	/// @brief Runs the update the last message queued.
	void settle() {
		board.window->render();
		board.executor.pumpUntil();
		board.window->render();
	}
	/// @brief What the labels show, a line each.
	/// @return It.
	[[nodiscard]] std::string shown() const { return shownTexts(&board.window->root()); }
	/// @brief Whether the last update was a partial one.
	/// @return true if it was.
	[[nodiscard]] bool partial() const { return !board.screen.lastUpdate().full; }
	/// @brief The id of the newest proposal, from the last review message the reviewer heard.
	/// @return It; -1 if none.
	[[nodiscard]] int newestProposal() const {
		int id = -1;
		for(const json& sent : board.studio.sent)
			if(sent.value("type", "") == "review")
				for(const json& proposal : sent.value("proposals", json::array())) id = proposal.value("id", id);
		return id;
	}
	/// @brief The agent proposes a note.
	/// @param message The proposal's message.
	/// @return The answer.
	json propose(const std::string& message) {
		return board.ask(board.agent,
		                 {{"type", "revision"}, {"message", message}, {"set", {{"/state/note", message}}}});
	}
};

/// @brief Whether a text holds a line.
/// @param text The text.
/// @param line The line, without its end.
/// @return true if it does.
bool holdsLine(const std::string& text, const std::string& line) { return text.contains(line + "\n"); }

/// @brief The line of a text that starts with a prefix.
/// @param text The text.
/// @param prefix The prefix.
/// @return The line, without its end; empty if there is none.
std::string lineOf(const std::string& text, const std::string& prefix) {
	const std::size_t start = text.find(prefix);
	if(start == std::string::npos) return "";
	return text.substr(start, text.find('\n', start) - start);
}

/// @brief Runs a command no rule allows, allows it always, runs an allowed one, undoes it and revokes the grant: each
/// shown on the board, through partial updates.
/// @param app The board.
void checkRuns(ReviewBoard& app) {
	// A run no rule allows waits, shown by the `when`
	const json waiting = app.board.run("addCard", {{"title", "Ship"}});
	REQUIRE(waiting["type"] == "waiting");
	app.settle();
	CHECK(holdsLine(app.shown(), "runs addCard:waiting"));
	CHECK(holdsLine(app.shown(), "a run waits"));
	CHECK(app.partial());

	// The reviewer allows it, always: it runs, and a grant is listed
	CHECK(app.board.decide(app.board.studio, "allowRun", waiting["run"], true)["type"] == "done");
	app.settle();
	CHECK(holdsLine(app.shown(), "runs addCard:ran"));
	CHECK(holdsLine(app.shown(), "grants agent(run:addCard)"));
	CHECK(holdsLine(app.shown(), "cards 2"));
	CHECK_FALSE(app.shown().contains("a run waits"));
	CHECK(app.partial());

	// An allowed run runs at once
	const json ran = app.board.run("moveCard", {{"card", "c1"}, {"to", "done"}});
	REQUIRE(ran["type"] == "ran");
	app.settle();
	CHECK(holdsLine(app.shown(), "runs addCard:ran,moveCard:ran"));
	CHECK(app.partial());

	// The agent undoes it
	const json undone = app.board.ask(app.board.agent, {{"type", "undoRun"}, {"run", ran["run"]}});
	CAPTURE(undone);
	CHECK(undone["type"] == "undone");
	app.settle();
	CHECK(holdsLine(app.shown(), "runs addCard:ran,moveCard:undone"));

	// The grant is revoked
	CHECK(app.board.ask(app.board.studio, {{"type", "revokeRun"}, {"rule", "agent(run:addCard)"}})["type"] == "done");
	app.settle();
	CHECK(holdsLine(app.shown(), "grants "));
	CHECK(app.partial());
}

} // namespace

TEST_CASE("format: a proposal, a decision, a run and a grant update only what reads them, never everything") {
	for(const bool verify : {false, true}) {
		CAPTURE(verify);
		ReviewBoard app(verify);
		app.settle();
		const std::string start = app.shown();
		CAPTURE(start);
		CHECK(holdsLine(start, "proposals "));
		CHECK(holdsLine(start, "runs "));
		CHECK(holdsLine(start, "grants "));
		CHECK(holdsLine(start, "peers 2"));
		CHECK(holdsLine(start, "preview none"));
		CHECK_FALSE(start.contains("a run waits"));
		const std::string history = lineOf(start, "history ");

		// A peer proposes: the proposals' label shows it
		CHECK(app.propose("first")["type"] == "proposed");
		app.settle();
		CHECK(holdsLine(app.shown(), "proposals first"));
		CHECK(app.partial());
		CHECK(holdsLine(app.shown(), "cards 1"));

		// The reviewer rejects it: gone
		const int first = app.newestProposal();
		REQUIRE(first >= 0);
		CHECK(app.board.ask(app.board.studio, {{"type", "reject"}, {"proposal", first}, {"reason", "no"}})["type"] ==
		      "done");
		app.settle();
		CHECK(holdsLine(app.shown(), "proposals "));
		CHECK(app.partial());

		checkRuns(app);

		// A third peer connects
		app.board.screen.connect(app.third, "studio");
		app.settle();
		CHECK(holdsLine(app.shown(), "peers 3"));

		// A proposal accepted is a new version: the history grows and the note changes
		const json proposed = app.propose("second");
		CHECK(proposed["type"] == "proposed");
		app.settle();
		const json accepted = app.board.ask(
		    app.board.studio, {{"type", "accept"}, {"proposal", proposed["proposal"]}, {"head", proposed["commit"]}});
		CAPTURE(accepted);
		CHECK(accepted["type"] == "done");
		app.settle();
		CHECK(holdsLine(app.shown(), "proposals "));
		CHECK(lineOf(app.shown(), "history ") != history);
		CHECK(app.board.state("note") == "second");

		CHECK(app.board.errors.empty());
	}
}
