/// @file
/// Tests of a server program over the Model Context Protocol (modules/server/agents), without a socket: what a role is
/// offered, what bounds a conversation, and that none decides or sees more than who it acts for.

#include "ApiHarness.hpp"

#include <affresco/agents/Agents.hpp>
#include <affresco/ask/Dialogue.hpp>

#include <algorithm>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace affresco;
using namespace affresco::server;
using namespace affresco::server::test;

namespace {

/// The example's server, for agents.
struct AgentRoom {
	/// Opens it. @param change Changes the options, or empty.
	explicit AgentRoom(const std::function<void(agents::AgentsOptions&)>& change = {}) {
		agents::AgentsOptions options;
		options.ask = [this](const std::function<Answer(Server&)>& question) {
			const std::scoped_lock lock(mutex);
			return room.said(question(room.server));
		};
		options.post = [this](const std::function<void(Server&)>& job) {
			const std::scoped_lock lock(mutex);
			job(room.server);
			return true;
		};
		options.signIn = [](const http::Call& call) -> std::variant<agents::Caller, Refusal> {
			auto who = ApiRoom::whoIs(call);
			if(auto* refusal = std::get_if<Refusal>(&who)) return std::move(*refusal);
			const auto& caller = std::get<api::Caller>(who);
			return agents::Caller{.viewer = caller.viewer, .session = caller.session};
		};
		options.begins = [this](const std::string& session, std::function<void()> end) -> std::function<void()> {
			ends.emplace_back(session, std::move(end));
			return [this] { ++ended; };
		};
		options.used = [this](const Viewer& viewer, const std::string& item) {
			used.push_back(viewer.id + " " + item);
		};
		options.clock = [this] { return *room.clock; };
		if(change) change(options);
		binding = std::make_shared<agents::Agents>(osteria(), std::move(options));
		agents::addTo(router, "/mcp", binding, std::size_t{64} << 10U);
	}
	/// Sends a request. @param method Its method. @param headers Its headers. @param body Its body. @return The answer.
	http::Answer send(const std::string& method, std::vector<http::Header> headers,
	                  const std::string& body = "") const {
		http::Request request;
		request.method = method;
		request.path = "/mcp";
		request.host = "127.0.0.1:7420";
		request.headers = std::move(headers);
		request.body = body;
		http::Router::Match match = router.match(request.method, request.path);
		REQUIRE(match.route != nullptr);
		http::Answer answer =
		    match.route->handler(gate.callOf(request, match, {.address = "127.0.0.1", .secure = false}));
		const auto fault = http::answerFault(answer);
		REQUIRE_MESSAGE(!fault, fault.value_or(""));
		return answer;
	}

	Room room;                                                          ///< The server.
	std::mutex mutex;                                                   ///< One at a time asks it.
	std::vector<std::pair<std::string, std::function<void()>>> ends;    ///< What ends each conversation, by sign-in.
	int ended = 0;                                                      ///< How many said that they ended.
	std::vector<std::string> used;                                      ///< What was asked for.
	std::shared_ptr<agents::Agents> binding;                            ///< The binding.
	http::Router router;                                                ///< Its routes.
	http::Gate gate{http::ServerOptions{.sessionCookie = "sid"}, 7420}; ///< What a request goes through.
};

/// The headers of a message. @param token Whose. @param session The conversation, or "". @return Them.
std::vector<http::Header> headersOf(const std::string& token, const std::string& session = "") {
	std::vector<http::Header> headers = {{.name = "authorization", .value = "Bearer " + token},
	                                     {.name = "accept", .value = "application/json, text/event-stream"}};
	if(!session.empty()) headers.push_back({.name = "mcp-session-id", .value = session});
	return headers;
}
/// A request of the protocol. @param id Its id. @param method Its method. @param params Its parameters. @return It.
std::string message(int id, const std::string& method, const json& params = json::object()) {
	return json{{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}}.dump();
}
/// The first message of a conversation. @return It.
std::string hello() {
	return message(1, "initialize",
	               {{"protocolVersion", "2025-11-25"},
	                {"capabilities", json::object()},
	                {"clientInfo", {{"name", "a test"}, {"version", "1"}}}});
}

/// An agent in a conversation.
class Agent {
public:
	/// Begins one. @param room The room. @param token Whose agent it is.
	Agent(const AgentRoom& room, std::string token) : room_(room), token_(std::move(token)) {
		const http::Answer answer = room.send("POST", headersOf(token_), hello());
		REQUIRE(answer.status == 200);
		REQUIRE_FALSE(answer.headers.empty());
		session = answer.headers.back().value;
		about = bodyOf(answer)["result"];
		CHECK(room.send("POST", headersOf(token_, session), R"({"jsonrpc":"2.0","method":"notifications/initialized"})")
		          .status == 202);
	}
	/// Asks something. @param method The method. @param params The parameters. @return The whole answer.
	json say(const std::string& method, const json& params = json::object()) {
		const http::Answer answer = room_.send("POST", headersOf(token_, session), message(++id_, method, params));
		if(!answer.stream) return bodyOf(answer);
		const Listening heard = ApiRoom::listen(answer);
		REQUIRE_FALSE(heard.stream->events.empty());
		CHECK(heard.stream->over);
		return json::parse(heard.stream->events.back().data);
	}
	/// Calls a tool. @param name Its name. @param with Its arguments. @return Its result, or the whole answer if it is
	/// an error.
	json tool(const std::string& name, const json& with = json::object()) {
		json said = say("tools/call", {{"name", name}, {"arguments", with}});
		return said.contains("result") ? said["result"] : said;
	}
	/// The names of what a list has. @param what `tools`, `resources`. @return Them.
	std::vector<std::string> names(const std::string& what) {
		std::vector<std::string> found;
		const json list = say(what + "/list")["result"][what];
		for(const json& one : list) found.push_back(one["name"]);
		return found;
	}

	std::string session; ///< The conversation's name.
	json about;          ///< What the server said of itself.

private:
	const AgentRoom& room_; ///< The room.
	std::string token_;     ///< Whose it is.
	int id_ = 1;            ///< The last message's.
};

} // namespace

TEST_CASE("agents: a role's commands and queries are tools, with hints that its code gives") {
	const AgentRoom room;
	Agent guest(room, "table-7");
	CHECK(guest.about["serverInfo"]["name"] == "osteria");
	CHECK(guest.about["instructions"].get<std::string>().contains("a person decides"));
	const std::vector<std::string> names = guest.names("tools");
	for(const char* name : {"menu", "placeOrder", "find", "definition", "undo"})
		CHECK(std::ranges::contains(names, name));
	for(const char* name : {"setPrice", "decide", "accept", "reject", "ask", "propose", "changed", "trace"})
		CHECK_MESSAGE(!std::ranges::contains(names, name), name);

	const json list = guest.say("tools/list")["result"]["tools"];
	const auto order = std::ranges::find(list, "placeOrder", [](const json& one) { return one["name"]; });
	REQUIRE(order != list.end());
	CHECK((*order)["annotations"]["readOnlyHint"] == false);
	CHECK((*order)["annotations"]["openWorldHint"] == true); // its ticket is printed
	CHECK((*order)["inputSchema"]["properties"].contains("lines"));
	CHECK((*order)["description"].get<std::string>().contains("Its rules:"));
	const auto menu = std::ranges::find(list, "menu", [](const json& one) { return one["name"]; });
	CHECK((*menu)["annotations"]["readOnlyHint"] == true);
}

TEST_CASE("agents: records come marked as data, and a run is refused by the rules like anyone's") {
	AgentRoom room;
	Agent guest(room, "table-7");
	const json menu = guest.tool("menu", {{"course", "main"}});
	CHECK(menu["structuredContent"]["note"] == json(ask::dataNote));
	CHECK(menu["structuredContent"]["data"].dump().contains("Carbonara"));
	const json done = guest.tool("placeOrder", carbonara());
	CHECK_FALSE(done.value("isError", false));
	CHECK(std::ranges::contains(room.used, "table-7 commands.placeOrder"));

	const json undone = guest.tool("undo", {{"undo", done["structuredContent"]["undo"]}});
	CHECK_MESSAGE(!undone.value("isError", false), undone.dump());

	const json refused = guest.tool("placeOrder", json::object());
	CHECK(refused["isError"] == true);
	CHECK(refused["structuredContent"]["kind"].is_string());
	CHECK(guest.tool("setPrice", {{"dish", "dish_carbonara"}, {"price", 1}}).contains("error")); // not a guest's
}

TEST_CASE("agents: the same message sent again is the same run") {
	const AgentRoom room;
	const Agent guest(room, "table-7");
	const std::string order = message(9, "tools/call", {{"name", "placeOrder"}, {"arguments", carbonara()}});
	const json first = bodyOf(room.send("POST", headersOf("table-7", guest.session), order));
	const json again = bodyOf(room.send("POST", headersOf("table-7", guest.session), order));
	CHECK_FALSE(first["result"].value("isError", false));
	CHECK(first["result"]["structuredContent"]["data"]["id"] == again["result"]["structuredContent"]["data"]["id"]);
}

TEST_CASE("agents: queries are resources, which can be followed") {
	const AgentRoom room;
	Agent guest(room, "table-7");
	CHECK(std::ranges::contains(guest.names("resources"), "menu"));
	const json read = guest.say("resources/read", {{"uri", "app://queries/menu"}});
	const std::string text = read["result"]["contents"][0]["text"];
	CHECK(json::parse(text)["note"] == json(ask::dataNote));
	CHECK(text.contains("Carbonara"));
	for(const char* uri :
	    {"app://queries/nothing", "app://queries/menu/x", "file:///etc/passwd", "app://queries/", ""}) {
		CHECK_MESSAGE(guest.say("resources/read", {{"uri", uri}}).contains("error"), uri);
		CHECK_MESSAGE(guest.say("resources/subscribe", {{"uri", uri}}).contains("error"), uri);
	}

	REQUIRE(guest.say("resources/subscribe", {{"uri", "app://queries/tableOrder"}}).contains("result"));
	const Listening feed = ApiRoom::listen(room.send("GET", headersOf("table-7", guest.session)));
	(void)guest.tool("placeOrder", carbonara());
	REQUIRE_FALSE(feed.stream->events.empty());
	const json told = json::parse(feed.stream->events.back().data);
	CHECK(told["method"] == "notifications/resources/updated");
	CHECK(told["params"]["uri"] == "app://queries/tableOrder");
	REQUIRE(guest.say("resources/unsubscribe", {{"uri", "app://queries/tableOrder"}}).contains("result"));

	// Who listens again takes the place of who did
	const Listening next = ApiRoom::listen(room.send("GET", headersOf("table-7", guest.session)));
	CHECK(feed.stream->over);
	CHECK_FALSE(next.stream->over);
}

TEST_CASE("agents: who isn't signed in, or not the one who began it, gets nothing of a conversation") {
	const AgentRoom room;
	const std::vector<http::Header> nobody = {{.name = "accept", .value = "application/json, text/event-stream"}};
	const http::Answer first = room.send("POST", nobody, hello());
	CHECK(first.status == 401);
	CHECK(first.headers.back().name == "WWW-Authenticate");
	CHECK(room.send("POST", headersOf("wrong"), hello()).status == 401);
	std::vector<http::Header> cookie = nobody;
	cookie.push_back({.name = "cookie", .value = "sid=table-7"}); // a page's cookie is no sign-in here
	CHECK(room.send("POST", cookie, hello()).status == 401);

	const Agent guest(room, "table-7");
	CHECK(guest.session.size() == 64);
	const std::string list = message(5, "tools/list");
	CHECK(room.send("POST", headersOf("table-8", guest.session), list).status == 404);
	CHECK(room.send("GET", headersOf("table-8", guest.session)).status == 404);
	CHECK(room.send("DELETE", headersOf("table-8", guest.session)).status == 404);
	CHECK(room.send("POST", headersOf("table-7", std::string(64, 'a')), list).status == 404);
	CHECK(room.send("POST", headersOf("table-7", guest.session), list).status == 200);
	CHECK(room.send("DELETE", headersOf("table-7", guest.session)).status == 204);
	CHECK(room.send("POST", headersOf("table-7", guest.session), list).status == 404);
	CHECK(room.ended == 1);
}

TEST_CASE("agents: what isn't one message of the protocol is refused") {
	const AgentRoom room;
	const Agent guest(room, "table-7");
	const auto status = [&](const std::string& body, const std::string& session) {
		return room.send("POST", headersOf("table-7", session), body).status;
	};
	for(const std::string& body :
	    {std::string("[1"), std::string("[]"), std::string("{}"), "[" + message(3, "ping") + "]",
	     std::string(R"({"jsonrpc":"1.0","id":1,"method":"ping"})"),
	     std::string(R"({"jsonrpc":"2.0","id":{},"method":"ping"})"),
	     std::string(R"({"jsonrpc":"2.0","id":null,"method":"ping"})"),
	     std::string(R"({"jsonrpc":"2.0","id":1,"method":7})"),
	     R"({"jsonrpc":"2.0","method":"ping","id":")" + std::string(200, 'x') + "\"}", std::string(5000, '[')})
		CHECK_MESSAGE(status(body, guest.session) == 400, body.substr(0, 80));
	CHECK(status(message(3, "ping"), "") == 400); // no session
	CHECK(status(hello(), guest.session) == 400); // twice
	CHECK(status(message(3, "ping"), guest.session) == 200);
	std::vector<http::Header> old = headersOf("table-7", guest.session);
	old.push_back({.name = "mcp-protocol-version", .value = "1999-01-01"});
	CHECK(room.send("POST", old, message(4, "ping")).status == 400);
	CHECK(room.send("GET", headersOf("table-7")).status == 400);
	std::vector<http::Header> plain = headersOf("table-7", guest.session);
	plain[1].value = "application/json";
	CHECK(room.send("POST", plain, message(4, "ping")).status == 406);
}

TEST_CASE("agents: conversations are bounded, each sign-in's and all of them, and an idle one ends") {
	const AgentRoom room([](agents::AgentsOptions& options) {
		options.limits.conversations = 3;
		options.limits.conversationsEach = 2;
	});
	const Agent first(room, "table-7");
	const Agent second(room, "table-7");
	const Agent third(room, "table-7"); // the first ends
	CHECK(room.binding->open() == 2);
	CHECK(room.send("POST", headersOf("table-7", first.session), message(5, "ping")).status == 404);
	const Agent other(room, "table-8");
	CHECK(room.send("POST", headersOf("kitchen"), hello()).status == 503);

	const Listening feed = ApiRoom::listen(room.send("GET", headersOf("table-8", other.session)));
	*room.room.clock += std::int64_t{31} * 60'000;
	room.binding->tidy();
	CHECK(room.binding->open() == 1); // the one somebody listens to
	feed.events.closed();
	room.binding->tidy();
	CHECK(room.binding->open() == 0);
	room.binding->stop();
	CHECK(room.send("POST", headersOf("table-7"), hello()).status == 503);
}

TEST_CASE("agents: one person's conversations leave room for everybody's, however often they sign in") {
	std::size_t signedIn = 0;
	AgentRoom room([&](agents::AgentsOptions& options) {
		options.limits.conversations = 8;
		options.limits.conversationsOfOne = 4;
		options.signIn = [&signedIn, known = options.signIn](const http::Call& call) {
			auto who = known(call);
			auto* const caller = std::get_if<agents::Caller>(&who);
			if(caller) caller->session += std::to_string(++signedIn); // a session of its own each time, of one grant
			return who;
		};
	});
	const auto begins = [&](const std::string& token) { return room.send("POST", headersOf(token), hello()); };
	for(int i = 0; i < 20; ++i) CHECK(begins("table-7").status == 200);
	CHECK(room.binding->open() == 4); // the older ones have ended
	CHECK(room.ended == 16);
	CHECK(begins("table-8").status == 200);
	CHECK(begins("kitchen").status == 200);
	CHECK(room.binding->open() == 6);
}

TEST_CASE("agents: a sign-in that ends takes its conversation with it") {
	AgentRoom room;
	const Agent guest(room, "table-7");
	const Listening feed = ApiRoom::listen(room.send("GET", headersOf("table-7", guest.session)));
	REQUIRE(room.ends.size() == 1);
	CHECK(room.ends[0].first == "s7");
	room.ends[0].second();
	CHECK(feed.stream->over);
	CHECK(room.binding->open() == 0);
	CHECK(room.ended == 1);
}

TEST_CASE("agents: words and proposals are handed on, and a proposal is only ever proposed") {
	std::vector<std::string> given;
	std::function<void(const json&)> later;
	const AgentRoom room([&](agents::AgentsOptions& options) {
		options.asked = [&](const Viewer& viewer, const json& message, std::function<void(const json&)> reply) {
			given.push_back(viewer.agent + " " + message.dump());
			later = std::move(reply);
		};
		options.proposed = [&](const Viewer& viewer, const json& message,
		                       const std::function<void(const json&)>& reply) {
			given.push_back(viewer.agent + " " + message.dump());
			reply({{"type", "proposed"}, {"id", 0}, {"proposal", "p_1"}, {"evidence", {{"rules", "neverOversell"}}}});
		};
	});
	Agent guest(room, "table-7");
	const std::vector<std::string> names = guest.names("tools");
	CHECK(std::ranges::contains(names, "ask"));
	CHECK(std::ranges::contains(names, "propose"));
	CHECK_FALSE(std::ranges::contains(names, "decide"));

	const http::Answer slow =
	    room.send("POST", headersOf("table-7", guest.session),
		          message(50, "tools/call", {{"name", "ask"}, {"arguments", {{"words", "What is there?"}}}}));
	const Listening heard = ApiRoom::listen(slow);
	CHECK(heard.stream->events.empty());
	CHECK(room.send("POST", headersOf("table-7", guest.session), message(50, "ping")).status == 400); // under way
	later({{"type", "answer"}, {"id", 0}, {"kind", "words"}, {"message", "Carbonara."}});
	REQUIRE(heard.stream->events.size() == 1);
	CHECK(heard.stream->over);
	const json answer = json::parse(heard.stream->events[0].data);
	CHECK(answer["id"] == 50);
	CHECK(answer["result"]["structuredContent"]["data"]["message"] == "Carbonara.");

	const json made =
	    guest.tool("propose", {{"message", "More."}, {"set", {{"/server/program/a.lisp/b", "(defn b [])"}}}});
	CHECK(made["structuredContent"]["data"]["proposal"] == "p_1");
	CHECK_FALSE(made.dump().contains("neverOversell")); // a guest is told nothing of rules they can't read
	CHECK(guest.tool("propose", {{"message", "More."}, {"set", json::object()}}).contains("error"));
	CHECK(guest.tool("decide", {{"proposal", "p_1"}, {"decision", "accept"}}).contains("error"));
	CHECK(given.size() == 2);
	CHECK(std::ranges::all_of(given, [](const std::string& one) { return one.starts_with("mcp "); }));
}

TEST_CASE("agents: the program is read by who may read it, and a trace and what changed likewise") {
	const AgentRoom room([](agents::AgentsOptions& options) {
		options.trace = [](const std::string& id) {
			return id == "t1" ? std::optional<std::string>("It took 3 ms.") : std::nullopt;
		};
		options.programAt = [](const std::string&) { return std::optional<json>(json::object()); };
	});
	Agent guest(room, "table-7");
	Agent owner(room, "owner");
	const std::string at = "/server/program/menu/controller.lisp/setPrice";
	CHECK(owner.tool("definition", {{"address", at}})["structuredContent"]["data"].contains("text"));
	CHECK(guest.tool("definition", {{"address", at}})["isError"] == true);
	CHECK(owner.tool("find", {{"words", "where is a price changed?"}}).dump().contains("setPrice"));
	CHECK_FALSE(guest.tool("find", {{"words", "where is a price changed?"}}).dump().contains("setPrice"));
	CHECK(owner.tool("trace", {{"trace", "t1"}}).dump().contains("3 ms"));
	CHECK(owner.tool("trace", {{"trace", "t2"}})["isError"] == true);
	CHECK(guest.tool("trace", {{"trace", "t1"}}).contains("error"));
	CHECK(owner.tool("changed", {{"since", "c0"}}).dump().contains("setPrice"));
	CHECK(owner.tool("find", {{"words", std::string(501, 'x')}}).contains("error"));
	CHECK(owner.tool("find", {{"words", 7}}).contains("error"));
}

TEST_CASE("agents: another program changes what is offered, and says so") {
	const AgentRoom room;
	Agent guest(room, "table-7");
	const Listening feed = ApiRoom::listen(room.send("GET", headersOf("table-7", guest.session)));
	json document = readServer(std::string(AFFRESCOUI_EXAMPLES) + "/osteria/server/index.server.lisp");
	json& queries = document["program"]["menu"]["controller.lisp"];
	std::string text = queries["menu"];
	const std::size_t quote = text.find('"');
	text.insert(quote + 1, "Changed. ");
	queries["menu"] = text;
	room.binding->use(std::make_shared<const Program>(document, "c2"));
	REQUIRE_FALSE(feed.stream->events.empty());
	CHECK(feed.stream->events.size() <= 2); // the tool, and the resource
	CHECK(json::parse(feed.stream->events[0].data)["method"].get<std::string>().contains("list_changed"));
	CHECK(guest.say("tools/list").dump().contains("Changed. "));
}
