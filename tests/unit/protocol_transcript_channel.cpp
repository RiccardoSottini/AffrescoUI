/// @file
/// @brief The protocol's transcript: every line three peers of the board app (CommandBoard.hpp) receive over a script
/// of messages (hello, getCommands, runs allowed, waiting and refused, undoRun, a revision, getDocument), compared
/// byte for byte with a fixture recorded from the earlier, slower code. A faster session must send exactly
/// what the slower one sent: the same messages, in the same order, with the same bytes.
///
/// The fixture, tests/unit/fixtures/protocol/transcript.txt, was recorded once from the unchanged code, by running
/// this test with AFFRESCOUI_RECORD_TRANSCRIPT set to that path. Only a change that means to change what a peer
/// receives may record it again, in a commit of its own that says which lines it changes and why.

#include "CommandBoard.hpp"

#include <affresco/core/Channel.hpp>
#include <affresco/core/Portable.hpp>

#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using commandboard::Board;
using commandboard::boardJson;

/// @brief A peer's end of a channel that keeps every line as it was sent, byte for byte.
class RawChannel final : public affresco::Channel {
public:
	/// @brief Keeps a line. @param message It.
	void send(std::string_view message) override { lines.emplace_back(message); }
	/// @brief Delivers a line as the peer would. @param line It.
	void receive(const std::string& line) { onMessage(line); }

	std::vector<std::string> lines; ///< Every line sent, oldest first.
};

/// @brief Replaces what changes from one run to the next with a fixed mark: every commit id (64 hexadecimal digits),
/// its first 7 digits as `short` gives them, and the values of the fields `time` and `expires`. Nothing else is
/// touched.
/// @param line A line a peer received.
/// @return It, normalised.
std::string normalised(const std::string& line) {
	// \x22 is a quotation mark: the patterns hold none, so they read the same to every tool
	static const std::regex hash(R"([0-9a-f]{64})");
	static const std::regex shortHash(R"((\x22short\x22:\x22)[0-9a-f]{7}\x22)");
	static const std::regex times(R"((\x22(?:time|expires)\x22:)(?:\x22[^\x22]*\x22|-?[0-9.eE+-]+))");
	constexpr char quote = '"';
	std::string text = std::regex_replace(line, hash, "<hash>");
	text = std::regex_replace(text, shortHash, std::string("$1<short>") + quote);
	return std::regex_replace(text, times, std::string("$1") + quote + "<time>" + quote);
}

/// @brief The fixture's path.
/// @return tests/unit/fixtures/protocol/transcript.txt.
std::filesystem::path fixturePath() {
	return std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY).parent_path() / "tests" / "unit" / "fixtures" /
	       "protocol" / "transcript.txt";
}

/// @brief Reads a whole text file.
/// @param path It.
/// @return Its text; "" if it can't be read.
std::string readText(const std::filesystem::path& path) {
	const std::ifstream file(path, std::ios::binary);
	std::ostringstream text;
	text << file.rdbuf();
	return text.str();
}

/// @brief The board app with a third peer, "viewer", whose data rules hide the state's `note`.
/// @return The document.
std::string transcriptBoard() {
	affresco::json document = affresco::json::parse(boardJson);
	document["state"]["note"] = "hidden from the viewer";
	document["permissions"]["data"] = affresco::json::array({{{"author", "viewer"}, {"never", {"/state/note"}}}});
	return document.dump();
}

/// @brief Three recorded peers of a board, and the script they follow.
struct Transcript {
	RawChannel agent;                      ///< The agent, recorded.
	RawChannel studio;                     ///< The reviewer, recorded.
	RawChannel viewer;                     ///< The limited peer, recorded; the channels outlive the board's sessions.
	Board board{false, transcriptBoard()}; ///< The app; its own two peers stay quiet.
	std::string text;                      ///< Every line each peer received, step by step.

	/// @brief Connects the recorded peers.
	Transcript() {
		board.screen.connect(agent, "agent");
		board.screen.connect(studio, "studio");
		board.screen.connect(viewer, "viewer");
		mark("connected");
	}

	/// @brief Adds what each peer received since the last mark to the text, under a heading.
	/// @param step What was done.
	void mark(const std::string& step) {
		text += "## " + step + "\n";
		for(auto [name, channel] : {std::pair{"agent", &agent}, {"studio", &studio}, {"viewer", &viewer}}) {
			for(const std::string& line : channel->lines) text += std::string(name) + " " + normalised(line) + "\n";
			channel->lines.clear();
		}
	}

	/// @brief Sends a message as a peer, lets the app settle, and marks the step.
	/// @param peer Who sends it.
	/// @param line The message.
	void say(RawChannel& peer, const std::string& line) {
		peer.receive(line);
		board.window->render();
		board.executor.pumpUntil();
		mark(line);
	}
};

} // namespace

TEST_CASE("protocol transcript: every line three peers receive is the recorded one, byte for byte") {
	Transcript t;
	t.say(t.agent, R"({"type": "getCommands", "id": 1, "filter": "card"})");
	t.say(t.agent, R"({"type": "getCommands", "id": 2, "all": true})");
	t.say(t.viewer, R"({"type": "getCommands", "id": 3, "all": true})");
	t.say(t.agent, R"({"type": "runCommand", "id": 4, "command": "moveCard",)"
	               R"( "arguments": {"card": "c1", "to": "done"}})");
	t.say(t.agent, R"({"type": "runCommand", "id": 5, "command": "addCard", "arguments": {"title": "Ship"}})");
	t.say(t.studio, R"({"type": "allowRun", "id": 6, "run": 2})");
	t.say(t.agent, R"({"type": "runCommand", "id": 7, "command": "noSuchCommand"})");
	t.say(t.agent, R"({"type": "runCommand", "id": 8, "command": "moveCard", "arguments": {"card": 3, "to": "x"}})");
	t.say(t.viewer, R"({"type": "runCommand", "id": 9, "command": "moveCard",)"
	                R"( "arguments": {"card": "c2", "to": "done"}})");
	t.say(t.agent, R"({"type": "undoRun", "id": 10, "run": 1})");
	t.say(t.agent, R"({"type": "revision", "id": 11, "author": "claude", "set": {"#title/text": "A board"}})");
	t.say(t.studio, R"({"type": "revision", "id": 12, "set": {"#title/text": "The board"}})");
	t.say(t.agent, R"({"type": "getDocument", "id": 13})");
	t.say(t.viewer, R"({"type": "getDocument", "id": 14})");
	t.say(t.studio, R"({"type": "getHistory", "id": 15})");

	if(const auto record = affresco::environmentVariable("AFFRESCOUI_RECORD_TRANSCRIPT")) {
		std::filesystem::create_directories(std::filesystem::path(*record).parent_path());
		std::ofstream(*record, std::ios::binary) << t.text;
	}
	const std::string expected = readText(fixturePath());
	REQUIRE_FALSE(expected.empty());
	// Line by line, so a difference names its place
	std::istringstream got(t.text), want(expected);
	std::string gotLine, wantLine;
	int line = 0;
	while(std::getline(want, wantLine)) {
		++line;
		CAPTURE(line);
		REQUIRE(std::getline(got, gotLine));
		CHECK(gotLine == wantLine);
	}
	CHECK_FALSE(std::getline(got, gotLine));
}
