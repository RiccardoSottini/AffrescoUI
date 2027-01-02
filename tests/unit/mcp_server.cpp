/// @file
/// The Model Context Protocol server, apart from any transport: the handshake, tools, resources, prompts, progress,
/// cancelling, and what it does with messages it can't use (modules/shared/mcp).

#include <affresco/mcp/Server.hpp>
#include <affresco/mcp/Stdio.hpp>

#include <doctest/doctest.h>

#include <any>
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using affresco::json;
using affresco::mcp::Request;
using affresco::mcp::Server;
using affresco::mcp::ServerOptions;
using affresco::mcp::Session;

namespace {

/// Keeps what a session sends.
struct Client {
	std::mutex mutex;                ///< Guards the lists.
	std::condition_variable changed; ///< Notified of each message.
	std::vector<json> messages;      ///< What was sent, in order.
	std::vector<json> about;         ///< The request each belongs to, or null.

	/// Gives what a session sends through.
	/// @return It.
	Session::Send send() {
		return [this](std::string_view message, const json& request) {
			const std::scoped_lock lock(mutex);
			messages.push_back(json::parse(message));
			about.push_back(request);
			changed.notify_all();
		};
	}

	/// Waits for some number of messages.
	/// @param count How many.
	void wait(std::size_t count) {
		std::unique_lock lock(mutex);
		changed.wait(lock, [&] { return messages.size() >= count; });
	}

	/// Gives the last message.
	/// @return It.
	json last() {
		const std::scoped_lock lock(mutex);
		return messages.empty() ? json() : messages.back();
	}
};

/// Makes a server with one tool, "echo", which gives its arguments back.
/// @param options What the server says of itself.
/// @return The server.
std::unique_ptr<Server> echoServer(ServerOptions options = {.name = "test", .version = "1"}) {
	auto server = std::make_unique<Server>(std::move(options));
	server->add(affresco::mcp::Tool{
	    .name = "echo", .description = "Gives back", .run = affresco::mcp::immediately([](Request& request) {
		                                                 return affresco::mcp::toolText(request.arguments().dump());
	                                                 })});
	return server;
}

/// Writes a request.
/// @param id Its id.
/// @param method Its method.
/// @param params Its parameters.
/// @return Its text.
std::string call(int id, std::string_view method, json params = json::object()) {
	return json{{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", std::move(params)}}.dump();
}

} // namespace

TEST_CASE("mcp: the handshake agrees on a version the client knows, and says what the server offers") {
	Client client;
	const auto server = echoServer({.name = "test",
	                                .version = "1",
	                                .instructions = "Use echo.",
	                                .experimental = {{"some/thing", json::object()}}});
	json introduced;
	Session session(*server, client.send(), {}, {.initialize = [&](const json& params) { introduced = params; }});
	CHECK(session.receive(call(1, "initialize", {{"protocolVersion", "2025-03-26"}, {"clientInfo", {{"name", "c"}}}})));
	const json result = client.last()["result"];
	CHECK(result["protocolVersion"] == "2025-03-26");
	CHECK(result["capabilities"].dump() == R"({"tools":{"listChanged":false},"experimental":{"some/thing":{}}})");
	CHECK(result["serverInfo"].dump() == R"({"name":"test","version":"1"})");
	CHECK(result["instructions"] == "Use echo.");
	CHECK(introduced["clientInfo"]["name"] == "c");
	session.receive(call(2, "initialize", {{"protocolVersion", "1999-01-01"}}));
	CHECK(client.last()["result"]["protocolVersion"] == "2025-11-25");
}

TEST_CASE("mcp: a tool is listed with its schema and called with its arguments") {
	Client client;
	const auto server = echoServer();
	Session session(*server, client.send());
	session.receive(call(1, "tools/list"));
	CHECK(client.last()["result"]["tools"].dump() ==
	      R"([{"name":"echo","description":"Gives back","inputSchema":{"type":"object"}}])");
	session.receive(call(2, "tools/call", {{"name", "echo"}, {"arguments", {{"a", 1}}}}));
	CHECK(client.last().dump() ==
	      R"({"jsonrpc":"2.0","id":2,"result":{"content":[{"type":"text","text":"{\"a\":1}"}],"isError":false}})");
	CHECK(client.about.back() == 2);
	CHECK(session.pending() == 0);
	session.receive(call(3, "tools/call", {{"name", "none"}}));
	CHECK(client.last()["error"].dump() == R"({"code":-32602,"message":"unknown tool 'none'"})");
	session.receive(call(4, "tools/call", {{"name", json::array({"echo"})}}));
	CHECK(client.last()["error"]["code"] == -32602);
	session.receive(call(5, "tools/call", {{"name", "echo"}, {"arguments", 5}}));
	CHECK(client.last()["error"]["code"] == -32602);
}

TEST_CASE("mcp: a message that can't be used costs that message, never the session") {
	Client client;
	const auto server = echoServer({.name = "test", .version = "1", .maxMessageBytes = 1 << 20});
	Session session(*server, client.send());
	const auto code = [&](const std::string& message) {
		session.receive(message);
		return client.last().contains("error") ? client.last()["error"]["code"].get<int>() : 0;
	};
	CHECK(code("{") == -32700);
	CHECK(code(std::string(200000, '[') + std::string(200000, ']')) == -32700);
	CHECK(code(R"({"jsonrpc":"2.0","id":1,"method":"ping","params":{"n":1e999}})") == -32700);
	CHECK(code("[" + call(1, "ping") + "]") == -32600); // a batch, which the protocol dropped
	CHECK(client.last()["id"].is_null());
	CHECK(code(R"({"jsonrpc":"2.0","id":2,"method":"ping","params":5})") == -32600);
	CHECK(client.last()["id"] == 2);
	CHECK(code(R"({"jsonrpc":"2.0","id":{"a":1},"method":"ping"})") == -32600);
	CHECK(code("\"" + std::string(1 << 20, 'x') + "\"") == -32600);
	CHECK(code(call(3, "no/such")) == -32601);
	CHECK(client.last()["error"]["message"] == "method not found: no/such");
	CHECK(code(call(4, "ping")) == 0);
	CHECK(client.last().dump() == R"({"jsonrpc":"2.0","id":4,"result":{}})");
	const std::size_t before = client.messages.size();
	CHECK_FALSE(session.receive(R"({"jsonrpc":"2.0","method":"notifications/unknown"})"));
	CHECK_FALSE(session.receive(R"({"jsonrpc":"2.0","id":9,"result":{}})")); // an answer to nothing asked
	CHECK(client.messages.size() == before);
}

TEST_CASE("mcp: a handler that fails answers, and one that drops its request too") {
	Client client;
	const auto server = echoServer();
	server->add(affresco::mcp::Tool{
	    .name = "fails", .description = "", .run = [](const auto&) { throw std::runtime_error("no host"); }});
	server->add(affresco::mcp::Tool{.name = "refuses", .description = "", .run = [](const auto&) {
		                                throw affresco::mcp::ProtocolError(affresco::mcp::ErrorCode::InvalidParams,
										                                   "x");
	                                }});
	server->add(affresco::mcp::Tool{.name = "drops", .description = "", .run = [](const auto&) {}});
	Session session(*server, client.send());
	session.receive(call(1, "tools/call", {{"name", "fails"}}));
	CHECK(client.last()["result"].dump() == R"({"content":[{"type":"text","text":"error: no host"}],"isError":true})");
	session.receive(call(2, "tools/call", {{"name", "refuses"}}));
	CHECK(client.last()["error"].dump() == R"({"code":-32602,"message":"x"})");
	session.receive(call(3, "tools/call", {{"name", "drops"}}));
	CHECK(client.last()["error"]["code"] == -32603);
	CHECK(session.pending() == 0);
}

TEST_CASE("mcp: a call answered later says its progress, and a cancelled one says nothing more") {
	Client client;
	const auto server = echoServer({.name = "test", .version = "1", .maxCalls = 2});
	std::vector<std::shared_ptr<Request>> held;
	server->add(affresco::mcp::Tool{
	    .name = "later", .description = "", .run = [&held](const auto& request) { held.push_back(request); }});
	std::optional<Session> session(std::in_place, *server, client.send());
	session->receive(call(1, "tools/call", {{"name", "later"}, {"_meta", {{"progressToken", "t"}}}}));
	session->receive(call(2, "tools/call", {{"name", "later"}}));
	CHECK(session->pending() == 2);
	CHECK(client.messages.empty());
	session->receive(call(2, "tools/call", {{"name", "later"}}));
	CHECK(client.last()["error"]["message"] == "invalid request: a call with this id is running");
	session->receive(call(3, "tools/call", {{"name", "later"}}));
	CHECK(client.last()["error"]["message"] == "too many calls at once: wait for one to end");

	held[0]->progress(1, 4, "one");
	CHECK(client.last().dump() == R"({"jsonrpc":"2.0","method":"notifications/progress","params":)"
	                              R"({"progressToken":"t","progress":1.0,"total":4.0,"message":"one"}})");
	CHECK(client.about.back() == 1);
	held[1]->progress(1); // nobody asked
	held[0]->answer(affresco::mcp::toolText("done"));
	CHECK(client.last()["result"]["content"][0]["text"] == "done");
	const std::size_t before = client.messages.size();
	held[0]->answer(affresco::mcp::toolText("again"));
	held[0]->progress(2);

	int told = 0;
	held[1]->onCancel([&told] { ++told; });
	session->receive(R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":2}})");
	CHECK(told == 1);
	CHECK(held[1]->cancelled());
	held[1]->answer(affresco::mcp::toolText("late"));
	CHECK(client.messages.size() == before);

	session->receive(call(4, "tools/call", {{"name", "later"}}));
	held[2]->onCancel([&told] { ++told; });
	session.reset(); // closing cancels what runs, and what it says then goes nowhere
	CHECK(told == 2);
	held[2]->answer(affresco::mcp::toolText("late"));
	CHECK(client.messages.size() == before);
}

TEST_CASE("mcp: resources are listed, read, made from templates and followed") {
	Client client;
	Server server({.name = "test", .version = "1", .listsChange = true});
	const auto read = affresco::mcp::immediately([](Request& request) {
		return affresco::mcp::resourceText(request.name(), "application/json", request.arguments().dump());
	});
	server.add(
	    affresco::mcp::Resource{.uri = "app://menu", .name = "menu", .mimeType = "application/json", .read = read});
	server.add(
	    affresco::mcp::ResourceTemplate{.uriTemplate = "app://orders/{id}/{part}", .name = "order", .read = read});
	Session session(server, client.send());
	session.receive(call(1, "resources/list"));
	CHECK(client.last()["result"].dump() ==
	      R"({"resources":[{"uri":"app://menu","name":"menu","mimeType":"application/json"}]})");
	session.receive(call(2, "resources/templates/list"));
	CHECK(client.last()["result"]["resourceTemplates"][0]["uriTemplate"] == "app://orders/{id}/{part}");
	session.receive(call(3, "resources/read", {{"uri", "app://orders/a%20b/lines"}}));
	CHECK(client.last()["result"]["contents"][0]["text"] == R"({"id":"a b","part":"lines"})");
	session.receive(call(4, "resources/read", {{"uri", "app://nothing"}}));
	CHECK(client.last()["error"]["code"] == -32002);

	session.receive(call(5, "resources/subscribe", {{"uri", "app://menu"}}));
	server.resourceUpdated("app://menu"); // the client isn't ready for notifications yet
	CHECK(client.last()["id"] == 5);
	session.receive(R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
	server.resourceUpdated("app://menu");
	CHECK(client.last().dump() ==
	      R"({"jsonrpc":"2.0","method":"notifications/resources/updated","params":{"uri":"app://menu"}})");
	session.receive(call(6, "resources/unsubscribe", {{"uri", "app://menu"}}));
	server.resourceUpdated("app://menu");
	CHECK(client.last()["id"] == 6);
	server.removeResource("app://menu");
	CHECK(client.last()["method"] == "notifications/resources/list_changed");
	session.receive(call(7, "resources/read", {{"uri", "app://menu"}}));
	CHECK(client.last()["error"]["code"] == -32002);
}

TEST_CASE("mcp: a template's variables are one part of an address each") {
	using affresco::mcp::matchTemplate;
	CHECK(matchTemplate("a://x", "a://x") == json::object());
	CHECK_FALSE(matchTemplate("a://x", "a://xy"));
	CHECK_FALSE(matchTemplate("a://x/{id}", "a://x/"));
	CHECK_FALSE(matchTemplate("a://x/{id}", "a://x/1/2"));
	CHECK(matchTemplate("a://x/{id}.json", "a://x/7.json") == json{{"id", "7"}});
	CHECK(matchTemplate("a://{a}/{b}", "a://1/%2") == json{{"a", "1"}, {"b", "%2"}});
	CHECK_FALSE(matchTemplate("a://{a", "a://1"));
}

TEST_CASE("mcp: prompts are listed and given, and a handler sees who the session is for") {
	Client client;
	Server server({.name = "test", .version = "1"});
	server.add(affresco::mcp::Prompt{.name = "hello",
	                                 .description = "Greets",
	                                 .get = affresco::mcp::immediately([](Request& request) {
		                                 return affresco::mcp::promptText(
		                                     "Greets", "Hello " + std::any_cast<std::string>(request.context()));
	                                 })});
	Session session(server, client.send(), std::string("Ada"));
	session.receive(call(1, "prompts/list"));
	CHECK(client.last()["result"].dump() == R"({"prompts":[{"name":"hello","description":"Greets"}]})");
	session.receive(call(2, "prompts/get", {{"name", "hello"}}));
	CHECK(client.last()["result"]["messages"][0]["content"]["text"] == "Hello Ada");
	session.receive(call(3, "prompts/get", {{"name", "bye"}}));
	CHECK(client.last()["error"]["message"] == "unknown prompt 'bye'");
}

TEST_CASE("mcp: calls on threads of their own answer whole messages, and the threads end with their keeper") {
	Client client;
	std::atomic<int> ran = 0;
	{
		affresco::mcp::CallThreads threads;
		const auto server = echoServer({.name = "test", .version = "1", .runner = [&](std::function<void()> work) {
			                                threads.run(std::move(work));
		                                }});
		server->add(
		    affresco::mcp::Tool{.name = "count", .description = "", .run = affresco::mcp::immediately([&ran](Request&) {
			                                                            ++ran;
			                                                            return affresco::mcp::toolText("ok");
		                                                            })});
		Session session(*server, client.send());
		for(int id = 0; id < 50; ++id) session.receive(call(id, "tools/call", {{"name", "count"}}));
		client.wait(50);
	}
	CHECK(ran == 50);
	CHECK(client.messages.size() == 50);
}
