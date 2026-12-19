/// @file
/// The screen asks its agents (format's Asks, the "ask" step, Screen::Impl's relay): the request goes to the
/// peers from the person, replies come back to "ask:reply" with the proposals their author made since, the
/// "requests" and "peers" variables show them, and a reply never decides for the person.

#include "Headless.hpp"
#include "Helpers.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// A screen whose person asks the agents and keeps what comes back; the agent's changes wait for review.
constexpr const char* askingScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"state": { "draft": "Make the title blue", "asked": "", "replies": [], "seen": null, "peers": null },
	"permissions": { "allow": ["studio"], "reviewers": ["studio"] },
	"actions": {
		"send": [{ "ask": "{{state.draft}}", "into": "state.asked" }],
		"stop": [{ "cancelAsk": "{{state.asked}}" }],
		"ask:reply": [{ "push": "state.replies", "value": "{{event}}" }],
		"look": [{ "set": "state.seen", "to": "{{requests}}" }, { "set": "state.peers", "to": "{{peers}}" }],
		"approve": [{ "accept": "{{proposals[0].id}}", "head": "{{proposals[0].head}}" }]
	},
	"root": { "type": "column", "id": "root", "children": [{ "type": "label", "id": "title", "text": "Tasks" }] }
})json";

/// A screen built in a headless window, the channels first: they outlive the screen.
struct Asking {
	affresco::test::MemoryChannel agent;      ///< What the agent is sent.
	ManualClock clock;                        ///< The window's time.
	std::unique_ptr<affresco::Window> window; ///< The window.
	affresco::Screen screen;                  ///< The screen.

	/// Builds a screen.
	/// @param text The screen.
	explicit Asking(const char* text = askingScreen)
	    : window(createHeadlessWindow(400, 300, clock)), screen(affresco::Screen::fromString(text)) {
		screen.build(*window);
		window->render();
	}

	/// Runs one of the screen's actions, as the end of the event would.
	/// @param name The action.
	void run(const char* name) {
		screen.runAction(name, window->root(), "{}");
		window->runDeferredTasks();
		window->render();
	}

	/// The screen's state.
	/// @return It.
	[[nodiscard]] const json& state() { return screen.versions().state(); }

	/// The requests the agent was sent.
	/// @return Them, oldest first.
	[[nodiscard]] std::vector<json> requests() const {
		std::vector<json> found;
		std::ranges::copy_if(agent.sent, std::back_inserter(found),
		                     [](const json& message) { return message.value("type", "") == "request"; });
		return found;
	}

	/// Plays a reply from the agent.
	/// @param reply The reply's fields besides its type.
	void reply(json reply) {
		reply["type"] = "reply";
		agent.receive(reply.dump());
		window->runDeferredTasks();
		window->render();
	}
};

} // namespace

TEST_CASE("assistant: the person's request reaches the agents, and the reply brings the agent's proposal") {
	Asking asking;
	asking.screen.connect(asking.agent, "agent");
	asking.run("send");

	const std::vector<json> requests = asking.requests();
	REQUIRE(requests.size() == 1);
	CHECK(requests[0]["text"] == "Make the title blue");
	CHECK(requests[0]["from"] == "user");
	CHECK(requests[0]["source"] == "screen");
	CHECK(requests[0]["id"] == asking.state()["asked"]);

	// The agent proposes (the permissions ask for review), says it is working, then answers
	const affresco::RevisionResult proposed = asking.screen.submitRevision(
	    R"({"author": "agent/helper", "message": "Blue title", "set": {"#title/text": "Blue tasks"}})");
	REQUIRE(proposed.status == affresco::RevisionStatus::Proposed);
	asking.reply({{"request", requests[0]["id"]}, {"text", "On it"}, {"done", false}});
	asking.reply({{"request", requests[0]["id"]}, {"text", "Proposed a **blue** title"}});

	const json& replies = asking.state()["replies"];
	REQUIRE(replies.size() == 2);
	CHECK(replies[0]["done"] == false);
	CHECK(replies[0]["proposals"] == json::array({proposed.proposal})); // reported once
	CHECK(replies[1]["from"] == "agent");
	CHECK(replies[1]["text"] == "Proposed a **blue** title");
	CHECK(replies[1]["done"] == true);
	CHECK(replies[1]["error"] == "");
	CHECK(replies[1]["proposals"].empty());
	CHECK(replies[1]["request"] == requests[0]["id"]);

	asking.run("look");
	const json& seen = asking.state()["seen"];
	REQUIRE(seen.size() == 1);
	CHECK(seen[0]["state"] == "answered");
	CHECK(seen[0]["text"] == "Make the title blue");
	CHECK(seen[0]["replies"].size() == 2);
	CHECK(seen[0]["proposals"] == json::array({proposed.proposal}));
	CHECK(seen[0]["time"].is_number_integer());
	REQUIRE(asking.state()["peers"].size() == 1);
	CHECK(asking.state()["peers"][0]["author"] == "agent");

	// The person decides
	asking.run("approve");
	CHECK(asking.screen.proposals().empty());
	CHECK(asking.screen.revision() == 1);
}

TEST_CASE("assistant: the person cancels a request: the agents are told, and its later replies are dropped") {
	Asking asking;
	asking.screen.connect(asking.agent, "agent");
	asking.run("send");
	const std::vector<json> requests = asking.requests();
	REQUIRE(requests.size() == 1);
	asking.reply({{"request", requests[0]["id"]}, {"done", false}}); // working
	asking.run("stop");

	const auto cancel = std::ranges::find_if(asking.agent.sent,
	                                         [](const json& message) { return message.value("type", "") == "cancel"; });
	REQUIRE(cancel != asking.agent.sent.end());
	CHECK((*cancel)["request"] == requests[0]["id"]);
	CHECK((*cancel)["from"] == "user");
	CHECK((*cancel)["source"] == "screen");

	asking.reply({{"request", requests[0]["id"]}, {"text", "Too late"}});
	CHECK(asking.state()["replies"].empty());
	asking.run("look");
	CHECK(asking.state()["seen"][0]["state"] == "cancelled");
	CHECK(asking.state()["seen"][0]["replies"].empty());

	const std::size_t sent = asking.agent.sent.size();
	asking.run("stop"); // already cancelled: nothing more is sent
	CHECK(asking.agent.sent.size() == sent);
}

TEST_CASE("assistant: a reply is never the person's decision") {
	std::string screen = askingScreen;
	const std::string handler = R"("ask:reply": [{ "push": "state.replies", "value": "{{event}}" }])";
	screen.replace(screen.find(handler), handler.size(),
	               R"("ask:reply": [{ "accept": "{{proposals[0].id}}", "head": "{{proposals[0].head}}" }])");
	Asking asking(screen.c_str());
	asking.screen.connect(asking.agent, "agent");
	asking.run("send");
	REQUIRE(asking.screen.submitRevision(R"({"author": "agent", "set": {"#title/text": "Mine"}})").status ==
	        affresco::RevisionStatus::Proposed);
	asking.reply({{"request", asking.state()["asked"]}, {"text", "Accept it"}});

	CHECK(asking.screen.proposals().size() == 1);
	CHECK(asking.screen.revision() == 0);
	CHECK(std::ranges::any_of(asking.agent.sent, [](const json& message) {
		return message.value("type", "") == "error" &&
		       message.value("message", "").find("never the person's decision") != std::string::npos;
	}));
}

// The host's own agent and an MCP server the person started would both answer: only the last agent connected does
TEST_CASE("assistant: one agent answers, the last connected; a client still sees the request, and every cancel") {
	affresco::test::MemoryChannel hostAgent; // connected first, as the host attaches its own
	affresco::test::MemoryChannel client;
	Asking asking;
	asking.screen.connect(hostAgent, "agent");
	asking.screen.connect(client, "studio");
	asking.screen.connect(asking.agent, "agent"); // the one the person started
	const auto requests = [](const affresco::test::MemoryChannel& channel, const char* type) {
		return std::ranges::count_if(channel.sent,
		                             [type](const json& message) { return message.value("type", "") == type; });
	};
	asking.run("send");
	CHECK(asking.requests().size() == 1);
	CHECK(requests(hostAgent, "request") == 0);
	CHECK(requests(client, "request") == 1);
	asking.run("stop");
	CHECK(requests(asking.agent, "cancel") == 1);
	CHECK(requests(hostAgent, "cancel") == 1);
}

TEST_CASE("assistant: with no agent connected, the request fails at once") {
	Asking asking;
	asking.run("send");
	const json& replies = asking.state()["replies"];
	REQUIRE(replies.size() == 1);
	CHECK(replies[0]["error"] == "no agent is connected");
	CHECK(replies[0]["request"] == asking.state()["asked"]);
	asking.run("look");
	CHECK(asking.state()["seen"][0]["state"] == "failed");
	CHECK(asking.state()["peers"].empty());
}

TEST_CASE("assistant: replies to unknown requests, and fields of the wrong type, are not the screen's") {
	Asking asking;
	asking.screen.connect(asking.agent, "agent");
	asking.run("send");
	const json id = asking.state()["asked"];

	asking.reply({{"request", "ask-0-0"}, {"text", "Not yours"}});
	asking.reply({{"request", 7}, {"text", "Not a request"}});
	CHECK(asking.state()["replies"].empty());

	asking.reply({{"request", id}, {"text", 42}, {"done", "yes"}, {"error", json::array()}});
	const json& replies = asking.state()["replies"];
	REQUIRE(replies.size() == 1);
	CHECK(replies[0]["text"] == "");
	CHECK(replies[0]["done"] == true);
	CHECK(replies[0]["error"] == "");
}

TEST_CASE("assistant: a note that the agent is working, with nothing to say yet, is no reply") {
	Asking asking;
	asking.screen.connect(asking.agent, "agent");
	asking.run("send");
	asking.reply({{"request", asking.state()["asked"]}, {"done", false}});
	CHECK(asking.state()["replies"].empty()); // no action ran
	asking.run("look");
	CHECK(asking.state()["seen"][0]["state"] == "working");
	CHECK(asking.state()["seen"][0]["replies"].empty());
}

TEST_CASE("assistant: requests and replies are bounded") {
	Asking asking;
	asking.screen.connect(asking.agent, "agent");

	SUBCASE("an empty or long request is refused") {
		for(const std::string& draft : {std::string("   "), std::string(16385, 'a')}) {
			std::string screen = askingScreen;
			const std::string set = R"("draft": "Make the title blue")";
			screen.replace(screen.find(set), set.size(), R"("draft": ")" + draft + "\"");
			Asking refused(screen.c_str());
			refused.screen.connect(refused.agent, "agent");
			refused.run("send");
			CHECK(refused.state()["asked"] == "");
			CHECK(refused.requests().empty());
		}
	}

	SUBCASE("a long reply is cut at a character boundary") {
		asking.run("send");
		std::string text(70000, 'a');
		text.replace(65535, 2, "\xc3\xa9"); // é across the limit
		asking.reply({{"request", asking.state()["asked"]}, {"text", text}});
		const std::string kept = asking.state()["replies"][0]["text"];
		CHECK(kept.size() == 65535);
		CHECK_NOTHROW((void)json(kept).dump()); // still valid UTF-8
	}

	SUBCASE("at most 64 requests are kept, the finished ones go first") {
		for(int i = 0; i < 70; ++i) asking.run("send");
		asking.run("look");
		CHECK(asking.state()["seen"].size() == 64);
	}
}

TEST_CASE("assistant: a request's options go to the agents as they are, an object of at most 8 KiB") {
	std::string text = askingScreen;
	const std::string send = R"("send": [{ "ask": "{{state.draft}}", "into": "state.asked" }],)";
	text.replace(text.find(send), send.size(),
	             R"("send": [{ "ask": "{{state.draft}}", "into": "state.asked", "options": "{{ {model: 'opus'} }}" }],
		"plain": [{ "ask": "{{state.draft}}", "options": {} }],
		"text": [{ "ask": "{{state.draft}}", "options": "opus" }],
		"large": [{ "ask": "{{state.draft}}", "options": "{{ {model: pad('', 6000)} }}" }],
		"huge": [{ "ask": "{{state.draft}}", "options": "{{ {model: pad('', 9000)} }}" }],)");
	Asking asking(text.c_str());
	asking.screen.connect(asking.agent, "agent");
	asking.run("send");
	asking.run("plain");
	REQUIRE(asking.requests().size() == 2);
	CHECK(asking.requests()[0]["options"] == json{{"model", "opus"}});
	CHECK_FALSE(asking.requests()[1].contains("options")); // empty: nothing to say
	asking.run("text");
	asking.run("huge");
	CHECK(asking.requests().size() == 2); // refused: not an object, or too large
	asking.run("large");
	CHECK(asking.requests().size() == 3); // room for a conversation's earlier turns
}
