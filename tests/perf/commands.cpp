/// @file
/// @brief The "command" group: what a peer's command run costs beyond the same steps run by the app. A board of cards
/// in its state, shown as a keyed list, has one card moved by an agent's runCommand (parsed, its arguments checked,
/// judged by the run rules, run under the agent's name, logged, answered with what changed) and by the same steps as
/// an action, each with its update and layout. On 400 cards, the run is also measured without its update (the
/// message's path alone), with a reviewer connected too, and for an agent whose data rules hide a state key.
/// "commands/list" is an agent's getCommands on Forge.

#include "Bench.hpp"

#include <affresco/core/Channel.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace affresco::bench {

namespace {

/// @brief The cards on the board, in its three sizes.
constexpr std::array<int, 3> boardSizes = {100, 400, 1600};

/// @brief A peer's end of a channel: keeps the last message the screen sent, and counts what it was sent.
class Peer final : public Channel {
public:
	/// @brief Keeps a message, and counts it. @param message It.
	void send(std::string_view message) override {
		last.assign(message);
		++messages;
		bytes += message.size();
	}
	/// @brief Delivers a message as the peer would. @param line It.
	void receive(const std::string& line) { onMessage(line); }
	/// @brief Starts counting again: at a step's start.
	void restart() noexcept {
		messages = 0;
		bytes = 0;
	}

	std::string last;       ///< What the screen sent last.
	std::size_t messages{}; ///< Messages sent since restart().
	std::size_t bytes{};    ///< Their bytes.
};

/// @brief What a board workload changes in the document: who else is connected, and what the agent may read.
enum class Variant : std::uint8_t {
	Plain,    ///< The agent alone, reading everything.
	TwoPeers, ///< A reviewer, "studio", connected too, as in the host.
	Limited,  ///< The agent's data rules hide a state key from it.
};

/// @brief A board of cards in its state, with "moveCard" as a command and "moveCardHere" as the app's own action.
/// @param cards How many.
/// @return The document.
json boardDocument(int cards) {
	json document = json::parse(R"json({
		"format": "affrescoui-screen", "version": 2,
		"permissions": { "allow": ["studio"], "reviewers": ["studio"], "run": { "allow": ["agent(moveCard)"] } },
		"actions": {
			"moveCard": { "title": "Move card",
				"arguments": { "card": { "type": "integer" }, "to": { "type": "string", "enum": ["todo", "doing", "done"] } },
				"do": [{ "set": "state.cards[card].column", "to": "{{to}}" }] },
			"moveCardHere": [{ "set": "state.cards[event.card].column", "to": "{{event.to}}" }]
		},
		"root": { "type": "panel", "children": [{ "type": "column", "children": [
			{ "type": "row", "repeat": { "for": "card", "in": "state.cards", "key": "{{card.id}}" }, "children": [
				{ "type": "label", "text": "{{card.title}}" }, { "type": "label", "text": "{{card.column}}" }
			] }
		] }] }
	})json");
	json list = json::array();
	for(int i = 0; i < cards; ++i)
		list.push_back({{"id", "c" + std::to_string(i)}, {"title", "Card " + std::to_string(i)}, {"column", "todo"}});
	document["state"]["cards"] = std::move(list);
	return document;
}

/// @brief A board loaded, with the agent's peer connected and the next card to move.
struct Board {
	LoadedScreen loaded;            ///< The screen.
	std::shared_ptr<Peer> agent;    ///< The agent's peer.
	std::shared_ptr<Peer> studio;   ///< The reviewer's peer (TwoPeers), or nullptr.
	std::function<json()> target{}; ///< The next run's arguments: another card each time.
};

/// @brief Loads a board of its own: each peer may run 30 commands at once (PeerLimits::runBurst), a workload's runs
/// and its warm-up among them.
/// @param context The context.
/// @param cards How many cards.
/// @param variant Who is connected, and what the agent reads.
/// @return The board.
Board loadBoard(Context& context, int cards, Variant variant) {
	json document = boardDocument(cards);
	if(variant == Variant::Limited) {
		document["state"]["secret"] = "hidden";
		document["permissions"]["data"] = json::array({{{"author", "agent"}, {"never", {"/state/secret"}}}});
	}
	Board board{.loaded = context.load(document, context.templateFolder("kanban")),
	            .agent = std::make_shared<Peer>(),
	            .studio = variant == Variant::TwoPeers ? std::make_shared<Peer>() : nullptr};
	board.loaded.screen.connect(*board.agent, "agent");
	if(board.studio) board.loaded.screen.connect(*board.studio, "studio");
	const auto count = std::make_shared<int>(0);
	board.target = [cards, count] {
		++*count;
		return json{{"card", (*count * 7919) % cards}, {"to", *count % 2 ? "done" : "todo"}};
	};
	return board;
}

/// @brief Sends the agent's run of moveCard, the counts restarted first.
/// @param board The board.
void sendRun(const Board& board) {
	board.agent->restart();
	if(board.studio) board.studio->restart();
	board.agent->receive(
	    json{{"type", "runCommand"}, {"id", 1}, {"command", "moveCard"}, {"arguments", board.target()}}.dump());
}

/// @brief Checks that the agent's last run ran.
/// @param board The board.
/// @throws std::runtime_error If it didn't.
void checkRan(const Board& board) {
	if(!board.agent->last.contains("\"ran\"")) throw std::runtime_error("moveCard: " + board.agent->last);
}

/// @brief Adds what the peers were sent in the last step to a result: `messages` and `bytes`, and the reviewer's.
/// @param board The board.
/// @param result The result.
void reportSent(const Board& board, json& result) {
	result["messages"] = board.agent->messages;
	result["bytes"] = board.agent->bytes;
	if(!board.studio) return;
	result["reviewerMessages"] = board.studio->messages;
	result["reviewerBytes"] = board.studio->bytes;
}

/// @brief Adds what the last update did to a result: whether it was full and why, the rows and the panels.
/// @param screen The screen.
/// @param result The result.
void reportUpdate(const Screen& screen, json& result) {
	const format::UpdateStatistics& update = screen.lastUpdate();
	result["full"] = update.full;
	result["fullReason"] = std::string(update.fullReason);
	result["rowsExpanded"] = update.rowsExpanded;
	result["panelsApplied"] = update.panelsApplied;
}

/// @brief Runs the updates the state changes queued, and lays the window out, without drawing.
/// @param window The window.
void settle(Window& window) {
	window.routeKey({Key::Unknown, 0, Action::Release, {}});
	static_cast<void>(window.panelAt({}));
}

/// @brief "command/<cards>": an agent's run of moveCard, and "command/<cards>/action": the same steps as an action.
/// One peer runs them all: its 25 runs and the warm-up fit in its 30 at once (PeerLimits::runBurst).
/// @param context The context.
/// @param cards How many cards.
/// @return The two workloads.
std::vector<Workload> boardWorkloads(Context& context, int cards) {
	const Board board = loadBoard(context, cards, Variant::Plain);
	Workload command{.name = "command/" + std::to_string(cards), .runs = 25};
	command.step = [board] {
		sendRun(board);
		settle(board.loaded.window);
		checkRan(board);
	};
	command.report = [board](json& result) {
		reportUpdate(board.loaded.screen, result);
		reportSent(board, result);
	};
	Workload action{.name = "command/" + std::to_string(cards) + "/action", .runs = 25};
	action.step = [board] {
		board.loaded.screen.runAction("moveCardHere", board.loaded.window.root(), board.target().dump());
		settle(board.loaded.window);
	};
	return {std::move(command), std::move(action)};
}

/// @brief The variants on 400 cards, each on a board of its own: "command/400/message" (the run without its update:
/// the message's path alone; the update runs once at the end, untimed), "command/400/two-peers" (a reviewer
/// connected too, which hears every run's review) and "command/400/limited" (the agent's data rules hide a key).
/// @param context The context.
/// @return The three workloads.
std::vector<Workload> variantWorkloads(Context& context) {
	constexpr int cards = 400;
	const Board message = loadBoard(context, cards, Variant::Plain);
	Workload alone{.name = "command/400/message", .runs = 25};
	alone.step = [message] {
		sendRun(message);
		checkRan(message);
	};
	alone.report = [message](json& result) {
		reportSent(message, result);
		settle(message.loaded.window);
	};
	std::vector<Workload> workloads;
	workloads.push_back(std::move(alone));
	for(const auto& [variant, suffix] : {std::pair{Variant::TwoPeers, "two-peers"}, {Variant::Limited, "limited"}}) {
		const Board board = loadBoard(context, cards, variant);
		Workload workload{.name = std::string("command/400/") + suffix, .runs = 25};
		workload.step = [board] {
			sendRun(board);
			settle(board.loaded.window);
			checkRan(board);
		};
		workload.report = [board](json& result) {
			reportUpdate(board.loaded.screen, result);
			reportSent(board, result);
		};
		workloads.push_back(std::move(workload));
	}
	return workloads;
}

} // namespace

std::vector<Workload> commandWorkloads(Context& context) {
	std::vector<Workload> workloads;
	for(const int cards : boardSizes) std::ranges::move(boardWorkloads(context, cards), std::back_inserter(workloads));
	std::ranges::move(variantWorkloads(context), std::back_inserter(workloads));
	const std::filesystem::path forge = context.examples() / "forge" / "json";
	Screen& screen = context.create(readFile(forge / "index.screen.json"), forge);
	const auto peer = std::make_shared<Peer>();
	screen.connect(*peer, "agent");
	Workload list{.name = "commands/list", .runs = 25};
	list.step = [peer] {
		peer->receive(R"({"type": "getCommands", "id": 1, "all": true})");
		if(!peer->last.contains("\"commands\"")) throw std::runtime_error("getCommands: " + peer->last);
	};
	list.report = [peer](json& result) { result["bytes"] = peer->last.size(); };
	workloads.push_back(std::move(list));
	return workloads;
}

} // namespace affresco::bench
