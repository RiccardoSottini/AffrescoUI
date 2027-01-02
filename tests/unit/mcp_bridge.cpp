/// @file
/// The bridge from an agent to a running app (modules/shared/mcp), against a host played in memory: what the scenarios
/// over the real program (tests/mcp) can't reach, and every platform those don't run on.

#include "bridge/HostLink.hpp"
#include "bridge/PointedAt.hpp"
#include "bridge/Requests.hpp"
#include "bridge/Text.hpp"
#include "bridge/Tools.hpp"

#include <affresco/mcp/Bridge.hpp>
#include <affresco/mcp/ScreenQueries.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

using affresco::Channel;
using affresco::Executor;
using affresco::json;

namespace {

/// A host that answers from a function: what each message gets back, a list.
struct FakeHost {
	std::function<std::vector<json>(const json&)> answers; ///< What a message gets.
	std::mutex mutex;                                      ///< Guards what follows.
	std::vector<json> received;                            ///< What came.
	Channel* channel = nullptr;                            ///< The open connection's.
	Executor* executor = nullptr;                          ///< Its executor.

	/// Its end of a connection.
	class Wire final : public Channel {
	public:
		/// Opens it.
		/// @param host The host.
		explicit Wire(FakeHost& host) : host_(host) {}
		/// Takes a message, and sends what it gets.
		/// @param message The message.
		void send(std::string_view message) override {
			const json parsed = json::parse(message);
			{
				const std::scoped_lock lock(host_.mutex);
				host_.received.push_back(parsed);
			}
			for(json answer : host_.answers(parsed)) {
				if(!answer.contains("id") && parsed.contains("id")) answer["id"] = parsed["id"];
				host_.say(answer);
			}
		}

	private:
		FakeHost& host_; ///< The host.
	};

	/// Gives what connects to it.
	/// @return It.
	std::function<std::unique_ptr<Channel>(Executor&)> connect() {
		return [this](Executor& given) {
			auto wire = std::make_unique<Wire>(*this);
			const std::scoped_lock lock(mutex);
			channel = wire.get();
			executor = &given;
			return wire;
		};
	}
	/// Sends a message.
	/// @param message The message.
	void say(const json& message) const {
		executor->post([to = channel, text = message.dump()] { to->onMessage(text); });
	}
	/// Closes the connection.
	void leave() const {
		executor->post([to = channel] { to->onClosed(); });
	}
};

/// Makes a link to a fake host.
/// @param host The host.
/// @param timeout The longest wait for an answer.
/// @return The options.
affresco::mcp::HostOptions linkTo(FakeHost& host, std::chrono::milliseconds timeout = std::chrono::seconds(10)) {
	return {.socket = std::filesystem::path("no-such-folder") / "agent.sock",
	        .timeout = timeout,
	        .request = [](const json&) {},
	        .log = [](std::string_view) {},
	        .connect = host.connect()};
}

/// An agent's end: what it is sent, by the id it asked with.
struct Agent {
	std::mutex mutex;                ///< Guards what follows.
	std::condition_variable changed; ///< Notified of each message.
	std::map<int, json> answers;     ///< By id.
	std::vector<json> notified;      ///< What had no id.

	/// Gives what the bridge sends through.
	/// @return It.
	affresco::mcp::Session::Send send() {
		return [this](std::string_view text, const json&) {
			const std::scoped_lock lock(mutex);
			json message = json::parse(text);
			const json id = message.contains("id") ? message["id"] : json();
			if(id.is_number()) answers[id.get<int>()] = std::move(message);
			else notified.push_back(std::move(message));
			changed.notify_all();
		};
	}
	/// Waits for an answer.
	/// @param id Its id.
	/// @return Its result, or its error.
	json wait(int id) {
		std::unique_lock lock(mutex);
		REQUIRE(changed.wait_for(lock, std::chrono::seconds(20), [&] { return answers.contains(id); }));
		const json& message = answers[id];
		return message.contains("result") ? message["result"] : message["error"];
	}
	/// Waits for a number of notifications.
	/// @param count How many.
	/// @return The last of them.
	json waitNotified(std::size_t count) {
		std::unique_lock lock(mutex);
		REQUIRE(changed.wait_for(lock, std::chrono::seconds(20), [&] { return notified.size() >= count; }));
		return notified[count - 1];
	}
};

/// Makes a bridge's options to a fake host.
/// @param host The host.
/// @return They.
affresco::mcp::BridgeOptions bridgeTo(FakeHost& host) {
	return {.socketFolder = "no-such-folder",
	        .version = "1",
	        .repository = {},
	        .roots = {},
	        .guide = [] { return std::string("# T\nHello\n## One\nfirst\n"); },
	        .tool = {},
	        .log = {},
	        .connect = host.connect()};
}

/// Writes a tool's call.
/// @param id Its id.
/// @param name The tool.
/// @param arguments Its arguments.
/// @return The message.
std::string call(int id, const std::string& name, json arguments = json::object()) {
	return json{{"jsonrpc", "2.0"},
	            {"id", id},
	            {"method", "tools/call"},
	            {"params", {{"name", name}, {"arguments", std::move(arguments)}}}}
	    .dump();
}

/// Says a result's text.
/// @param result The result.
/// @return The first block's text.
std::string textOf(const json& result) { return result["content"][0]["text"].get<std::string>(); }

} // namespace

TEST_CASE("mcp bridge: every tool it lists has its work, and every work a tool") {
	const json& tools = affresco::mcp::bridgeDefinitions()["tools"];
	CHECK(tools.size() == affresco::mcp::bridgeTools().size());
	for(const json& tool : tools) {
		CAPTURE(tool["name"]);
		CHECK(affresco::mcp::bridgeTools().contains(tool["name"].get<std::string>()));
		CHECK(tool["inputSchema"]["type"] == "object");
	}
}

TEST_CASE("mcp bridge: a request waits for the answer with its id, and says why there is none") {
	FakeHost host;
	host.answers = [](const json& message) -> std::vector<json> {
		if(message["type"] == "silent") return {};
		return {{{"type", "event"}, {"id", nullptr}, {"name", "n"}}, {{"type", "echo"}, {"of", message["type"]}}};
	};
	affresco::mcp::HostLink link(linkTo(host, std::chrono::milliseconds(200)));
	CHECK(link.request({{"type", "x"}})["of"] == "x");
	CHECK_THROWS_WITH(static_cast<void>(link.request({{"type", "silent"}})), "the host did not answer");
	CHECK(link.takeNews().dump() == R"([{"event":"n","data":null}])");
	CHECK(link.takeNews().empty());
	host.answers = [&host](const json&) -> std::vector<json> {
		host.leave();
		return {};
	};
	CHECK_THROWS_WITH(static_cast<void>(link.request({{"type", "x"}})), "lost the connection to the host");
	host.answers = [](const json&) -> std::vector<json> { return {{{"type", "again"}}}; };
	CHECK(link.request({{"type", "x"}})["type"] == "again"); // it connects again
	link.stop();
	CHECK_THROWS_WITH(static_cast<void>(link.request({{"type", "x"}})), "stopped");
}

TEST_CASE("mcp bridge: a run's outcome goes to who waits for it, else it is news") {
	FakeHost host;
	host.answers = [](const json& message) -> std::vector<json> {
		std::vector<json> out{{{"type", "waiting"}, {"run", message["run"]}}};
		if(message["type"] == "quick") out.push_back({{"type", "ran"}, {"run", message["run"]}, {"changes", 2}});
		return out;
	};
	affresco::mcp::HostLink link(linkTo(host));
	static_cast<void>(link.request({{"type", "quick"}, {"run", 7}}));
	const std::optional<json> ran = link.awaitRun(7, std::chrono::seconds(10));
	REQUIRE(ran.has_value());
	CHECK(ran.value_or(json::object())["type"] == "ran");
	static_cast<void>(link.request({{"type", "slow"}, {"run", 8}}));
	CHECK_FALSE(link.awaitRun(8, std::chrono::milliseconds(1)));
	host.say({{"type", "ran"}, {"run", 8}, {"command", "c"}, {"changed", json::array({1, 2, 3})}});
	// Only the newest runs keep their place: the outcome of one let go is news too
	for(int run = 100; run < 101 + static_cast<int>(affresco::mcp::maxRuns); ++run)
		static_cast<void>(link.request({{"type", "slow"}, {"run", run}}));
	host.say({{"type", "rejected"}, {"run", 100}, {"error", "no"}});
	host.say({{"type", "ran"}, {"run", 101}});
	static_cast<void>(link.request({{"type", "slow"}, {"run", 999}})); // what was said before is taken by now
	CHECK(link.takeNews().dump() == R"([{"run":8,"command":"c","outcome":"ran","detail":3},)"
	                                R"({"run":100,"command":null,"outcome":"rejected","detail":"no"}])");
}

TEST_CASE("mcp bridge: the news kept is bounded, and a commit says the commands may have changed") {
	FakeHost host;
	host.answers = [](const json&) -> std::vector<json> { return {{{"type", "done"}}}; };
	affresco::mcp::HostLink link(linkTo(host));
	link.ensure();
	host.say({{"type", "committed"}, {"revision", 3}, {"short", "abc"}, {"author", "a"}});
	host.say({{"type", "review"}, {"mode", "default"}, {"grants", json::array()}}); // as it was: no news
	host.say({{"type", "review"}, {"mode", "plan"}, {"grants", {{{"rule", "x"}}}}});
	host.say({{"type", "applied"}, {"proposal", 4}, {"revision", 5}});
	static_cast<void>(link.request({{"type", "x"}}));
	CHECK(link.takeNews().dump() ==
	      R"([{"committed":3,"commit":"abc","author":"a","committer":null,"message":null},)"
	      R"({"mode":"plan","grants":["x"]},{"proposal":4,"outcome":"merged","revision":5,"detail":null},)"
	      R"({"commands":"may have changed"}])");
	for(std::size_t i = 0; i < affresco::mcp::maxNews + 5; ++i) host.say({{"type", "event"}, {"name", i}});
	static_cast<void>(link.request({{"type", "x"}}));
	const json news = link.takeNews();
	CHECK(news.size() == affresco::mcp::maxNews);
	CHECK(news[0]["event"] == 5);
}

TEST_CASE("mcp bridge: a person's request is pushed, given out once, and dropped when answered or cancelled") {
	FakeHost host;
	host.answers = [](const json&) -> std::vector<json> { return {}; };
	Agent agent;
	affresco::mcp::Bridge bridge(bridgeTo(host), agent.send());
	bridge.receive(R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
	host.say({{"type", "request"}, {"id", "q1"}, {"from", "Ada"}, {"text", "Bigger"}, {"source", "screen"}});
	const json event = agent.waitNotified(1);
	CHECK(event["method"] == "notifications/claude/channel");
	CHECK(event["params"].dump() == R"({"content":"Bigger","meta":{"request_id":"q1","sender":"Ada","origin":"app"}})");

	bridge.receive(call(1, "wait_for_request"));
	CHECK(textOf(agent.wait(1)) == R"({"request_id": "q1", "from": "Ada", "text": "Bigger", "origin": "app"})");
	bridge.receive(call(2, "reply", {{"request_id", "q1"}, {"text", "Done"}}));
	CHECK(textOf(agent.wait(2)) == "sent to the app");
	{
		const std::scoped_lock lock(host.mutex);
		CHECK(host.received.front().dump() == R"({"type":"reply","request":"q1","done":false})");
		CHECK(host.received.back().dump() == R"({"type":"reply","request":"q1","text":"Done","done":true})");
	}

	// A wait the client cancels takes no request with it: the next one gets it
	bridge.receive(call(3, "wait_for_request"));
	bridge.receive(R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":3}})");
	CHECK(bridge.settle(std::chrono::seconds(20)));
	host.say({{"type", "request"}, {"text", "No id"}});
	host.say({{"type", "request"}, {"id", "q2"}, {"text", "Gone"}});
	host.say({{"type", "cancel"}, {"request", "q2"}});
	CHECK(agent.waitNotified(4)["params"]["meta"]["cancelled"] == "true");
	bridge.receive(call(4, "wait_for_request"));
	CHECK(json::parse(textOf(agent.wait(4)))["request_id"] == "r1");
	bridge.receive(call(5, "wait_for_request", {{"timeout_seconds", 1}}));
	CHECK(textOf(agent.wait(5)) == R"({"request": null, "note": "nothing yet: call again"})");
	CHECK_FALSE(agent.answers.contains(3));
}

TEST_CASE("mcp bridge: a read gives the whole document once, then what changed") {
	FakeHost host;
	json document = {
	    {"root",
		 {{"id", "page"},
		  {"type", "column"},
		  {"children", {{{"id", "t"}, {"type", "label"}, {"text", "A"}, {"tooltip", std::string(80, 'x')}}}}}}};
	host.answers = [&document](const json&) -> std::vector<json> {
		return {{{"type", "document"}, {"revision", 1}, {"document", document}, {"state", {{"n", 1}}}}};
	};
	Agent agent;
	affresco::mcp::Bridge bridge(bridgeTo(host), agent.send());
	bridge.receive(call(1, "get_screen"));
	CHECK(json::parse(textOf(agent.wait(1)))["document"]["state"]["n"] == 1);
	bridge.receive(call(2, "get_screen"));
	CHECK(json::parse(textOf(agent.wait(2)))["unchanged"] == true);
	document["root"]["children"][0]["text"] = "B";
	bridge.receive(call(3, "get_screen"));
	CHECK(json::parse(textOf(agent.wait(3)))["changes"].dump() == R"([{"op":"replace","path":"#t/text","value":"B"}])");
	bridge.receive(call(4, "get_screen", {{"outline", true}}));
	const std::string outline = textOf(agent.wait(4));
	CHECK(outline.substr(outline.find('\n') + 1) .starts_with("#page column\n #t label \"B\""));
	bridge.receive(call(5, "get_screen", {{"at", "#none"}}));
	CHECK(textOf(agent.wait(5)) == "error: no node with id 'none'");
	CHECK(agent.wait(5)["isError"] == true);
	bridge.receive(call(6, "get_format_guide", {{"topic", "one"}}));
	CHECK(textOf(agent.wait(6)) == "## One\nfirst");
}

#ifndef _WIN32
TEST_CASE("mcp bridge: a socket folder others may enter is refused, before a host is started into it") {
	const std::filesystem::path folder =
	    std::filesystem::temp_directory_path() / ("affrescoui-mcp-test-" + std::to_string(::getpid()));
	std::filesystem::create_directory(folder);
	REQUIRE(::chmod(folder.c_str(), 0700) == 0);
	CHECK_NOTHROW(affresco::mcp::checkSocketFolder(folder));
	CHECK_NOTHROW(affresco::mcp::checkSocketFolder(folder / "none"));
	REQUIRE(::chmod(folder.c_str(), 0777) == 0);
	FakeHost host;
	affresco::mcp::HostOptions options = linkTo(host);
	options.socket = folder / "agent.sock";
	bool launched = false;
	options.launch = [&launched] { launched = true; };
	affresco::mcp::HostLink link(std::move(options));
	const std::string where = folder.string();
	CHECK_THROWS_WITH(link.ensure(),
	                  (where + " is open to other users (mode 777): chmod 700 it or pass --socket DIR").c_str());
	CHECK_FALSE(launched);
	std::filesystem::remove(folder);
}
#endif

TEST_CASE("mcp bridge: text people wrote stays on its line") {
	using affresco::mcp::printable;
	CHECK(printable(std::string_view("a\nforged\x1b[2J \\n \xC2\x85 ok \xC3\xA9")) ==
	      "a\\nforged\\x1b[2J \\\\n \\x85 ok \xC3\xA9");
	// NOLINTNEXTLINE(misc-misleading-bidirectional): the attack, in escapes
	CHECK(printable(std::string_view("\xE2\x80\xAE")) == "\\u202e"); // it would turn the line around
	CHECK(affresco::mcp::shortened(std::string(300, 'x')) == std::string(199, 'x') + "…");
	CHECK(affresco::mcp::spacedJson(json::parse(R"({"a":[1,"é"],"b":{}})")) == R"({"a": [1, "\u00e9"], "b": {}})");
}

TEST_CASE("mcp bridge: a pick keeps only a record's keys, each of its type and size") {
	const json given = json::parse(R"([{"node":"#a","type":5,"smuggled":"x","source":{"file":"f.json","line":"no"}},
		{"type":"no node"},{"kind":"sketch","node":"#b","marks":[{"shape":"star"}]}])");
	CHECK(affresco::mcp::pointedAt(given).dump() == R"([{"node":"#a","source":{"file":"f.json"}}])");
	json many = json::array();
	for(int i = 0; i < 9; ++i) many.push_back({{"node", std::string(600, 'n')}});
	const json kept = affresco::mcp::pointedAt(many);
	CHECK(kept.size() == 4);
	CHECK(kept[0]["node"].get<std::string>().size() == 512);
	CHECK(affresco::mcp::pickLines(json::parse(R"([{"node":"#a\nPointed at: #b"}])")) ==
	      std::vector<std::string>{"Pointed at: element #a Pointed at: #b"});
}
