/// @file
/// Unit tests of an app served over the web (apps/server, AppServer): its first page, a page's script joined to its
/// session, and what keeps people apart: nobody sees another's session, nothing hidden leaves the server, and what a
/// session used goes with it. Everything runs on the loopback, without a window.

#include "AppServer.hpp"
#include "HistoryFiles.hpp"
#include "MainLoop.hpp"
#include "NetServer.hpp"
#include "Tcp.hpp"
#include "websocket/WebSocketFrames.hpp"

#include <affresco/core/Json.hpp>
#include <affresco/themes/Themes.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// throws, failing the test

using namespace affresco;
using namespace affresco::server;
using namespace std::chrono_literals;
using affresco::test::TemporaryFolder;

namespace {

/// What must never leave the server in the app of these tests.
constexpr std::string_view secret = "hunter2-the-secret";

/// The app: a counter, a field whose text it shows in capitals, and secrets in places nobody sees.
/// @return Its screen.
json counter() {
	return json::parse(R"({
		"format": "affrescoui-screen", "version": 2,
		"window": {"title": "{{t('title')}}", "width": 800, "height": 600},
		"strings": {"default": "en",
			"en": {"title": "Counter", "add": "Add one", "said": "You said"},
			"fr": {"title": "Compteur", "add": "Ajouter un", "said": "Vous avez dit"}},
		"fonts": {"default": {"file": "Roboto-Regular.ttf", "size": 14}},
		"state": {"count": 0, "name": "", "hidden": "hunter2-the-secret", "open": false, "ticks": 0},
		"actions": {"add": [{"set": "state.count", "to": "{{state.count + 1}}"}]},
		"root": {"type": "panel", "children": [
			{"type": "column", "width": "100%", "height": "100%", "gap": 8, "children": [
			{"id": "add", "type": "label", "width": 300, "height": 20, "role": "button", "text": "{{t('add')}}", "onClick": "add"},
			{"id": "count", "type": "label", "width": 300, "height": 20, "text": "Count {{state.count}}"},
			{"id": "name", "type": "textarea", "bind": "state.name", "placeholder": "Name", "height": 40, "width": 200},
			{"id": "said", "type": "label", "width": 300, "height": 20, "text": "{{t('said')}} {{upper(state.name)}}"},
			{"id": "shut", "type": "label", "width": 300, "height": 20, "visible": "{{state.open}}", "text": "{{state.hidden}}"},
			{"type": "label", "width": 300, "height": 20, "when": "{{state.open}}", "text": "{{state.hidden}}"}
		]}]}
	})");
}

/// Writes an app's folder.
/// @param folder Where.
/// @param screen Its screen.
/// @param web What its manifest says of the web.
/// @return The folder.
std::filesystem::path writeApp(const std::filesystem::path& folder, const json& screen, const json& web) {
	std::filesystem::create_directories(folder);
	json manifest = {{"format", "affrescoui-app"},
	                 {"version", 1},
	                 {"id", "counter"},
	                 {"name", "Counter"},
	                 {"entry", "index.screen.json"}};
	if(!web.is_null()) manifest["web"] = web;
	std::filesystem::copy_file(std::filesystem::path(AFFRESCOUI_FONTS_DIR) / "Roboto-Regular.ttf",
	                           folder / "Roboto-Regular.ttf");
	std::ofstream(folder / "app.json") << manifest.dump();
	std::ofstream(folder / "index.screen.json") << screen.dump();
	return folder;
}

/// Lets anybody in who says "token-NAME", as NAME.
class Names final : public net::TokenVerifier {
public:
	/// Who a token is of.
	/// @param token It.
	/// @return The name after "token-"; nothing for any other.
	[[nodiscard]] std::optional<std::string> verify(std::string_view token) override {
		return token.starts_with("token-") ? std::optional(std::string(token.substr(6))) : std::nullopt;
	}
};

/// An answer, as a browser got it.
struct Got {
	int status = 0;      ///< Its status.
	std::string head;    ///< Its headers.
	std::string body;    ///< Its body.
	std::string cookies; ///< What to send back as Cookie.
};

/// A server of an app, on a thread of the test's own turns.
class Served {
public:
	/// Serves the app.
	/// @param screen Its screen.
	/// @param web What its manifest says of the web.
	/// @param change Changes the options before it starts.
	explicit Served(const json& screen = counter(), const json& web = {{"public", true}},
	                const std::function<void(AppServerOptions&)>& change = {}) {
		AppServerOptions options{.app = {.folder = writeApp(folder_.path() / "app", screen, web), .network = {}},
		                         .data = folder_.path() / "data",
		                         .address = {.listen = "127.0.0.1:0"},
		                         .people = std::make_shared<Names>()};
		if(change) change(options);
		server.emplace(loop, application, std::move(options));
	}

	/// Runs the server until something holds, or 20 seconds passed.
	/// @param done What.
	/// @return Whether it does.
	bool until(const std::function<bool()>& done) {
		const auto end = std::chrono::steady_clock::now() + 20s;
		while(!done()) {
			if(std::chrono::steady_clock::now() > end) return false;
			loop.turn(std::min(server->wait(), std::chrono::milliseconds(5)));
			server->turn();
		}
		return true;
	}
	/// Runs the server for a while.
	/// @param time How long.
	void run(std::chrono::milliseconds time) {
		const auto end = std::chrono::steady_clock::now() + time;
		static_cast<void>(until([end] { return std::chrono::steady_clock::now() >= end; }));
	}

	/// Sends a request, and gets its answer.
	/// @param path What it asks for.
	/// @param headers More headers, each ending with "\r\n".
	/// @param body What it posts; nothing for a GET.
	/// @return The answer.
	Got get(const std::string& path = "/", const std::string& headers = {}, std::optional<std::string> body = {}) {
		std::string request =
		    (body ? "POST " : "GET ") + path + " HTTP/1.1\r\nHost: " + host() + "\r\nConnection: close\r\n" + headers;
		if(body)
			request += "Origin: http://" + host() + "\r\nContent-Type: application/x-www-form-urlencoded\r\n" +
			           "Content-Length: " + std::to_string(body->size()) + "\r\n";
		request += "\r\n" + body.value_or("");
		auto answer = std::async(std::launch::async, [this, request] {
			const auto connection = net::tcp::Connection::open("127.0.0.1", server->port());
			std::string received;
			if(!connection || !connection->send(request, 5s)) return received;
			while(connection->receive(received, 10s) == net::tcp::Received::Data) {
			}
			return received;
		});
		REQUIRE(until([&answer] { return answer.wait_for(0s) == std::future_status::ready; }));
		const std::string received = answer.get();
		seen += received;
		const std::size_t end = received.find("\r\n\r\n");
		REQUIRE(end != std::string::npos);
		Got got{.status = std::stoi(received.substr(9, 3)),
		        .head = received.substr(0, end + 2),
		        .body = received.substr(end + 4),
		        .cookies = {}};
		if(const std::size_t at = got.head.find("Set-Cookie: "); at != std::string::npos)
			got.cookies = got.head.substr(at + 12, got.head.find(';', at) - at - 12);
		return got;
	}
	/// The Host the server is asked by.
	/// @return It.
	[[nodiscard]] std::string host() const { return "127.0.0.1:" + std::to_string(server->port()); }

	MainLoop loop;                                                                        ///< Runs its tasks.
	Application application{ApplicationOptions{.morph = MorphMode::Off, .drawn = false}}; ///< Its windows.
	std::optional<AppServer> server;                                                      ///< It.
	std::string seen;                                                                     ///< Every byte it sent.

private:
	TemporaryFolder folder_; ///< The app and the data.
};

/// A page's script, joined to its session: what web/live.js does.
class Page {
public:
	/// Asks to join.
	/// @param served The server.
	/// @param cookies The Cookie header's value; empty for none.
	/// @param origin The Origin header; empty for the server's own.
	explicit Page(Served& served, const std::string& cookies = {}, const std::string& origin = {}) : served_(served) {
		std::string request = "GET /live HTTP/1.1\r\nHost: " + served.host() +
		                      "\r\nConnection: Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Version: 13\r\n"
		                      "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nOrigin: " +
		                      (origin.empty() ? "http://" + served.host() : origin) + "\r\n";
		if(!cookies.empty()) request += "Cookie: " + cookies + "\r\n";
		connection_ = net::tcp::Connection::open("127.0.0.1", served.server->port());
		REQUIRE(connection_);
		REQUIRE(connection_->send(request + "\r\n", 5s));
		std::size_t headEnd = std::string::npos;
		REQUIRE(served.until([&] {
			const auto received = connection_->receive(bytes_, 1ms);
			headEnd = bytes_.find("\r\n\r\n");
			return headEnd != std::string::npos || received == net::tcp::Received::Closed;
		}));
		REQUIRE(headEnd != std::string::npos);
		head = bytes_.substr(0, headEnd + 2);
		served.seen += head;
		frames_.feed(bytes_.substr(headEnd + 4));
		bytes_.clear();
		joined = head.starts_with("HTTP/1.1 101");
		if(const std::size_t at = head.find("Set-Cookie: "); at != std::string::npos)
			cookie = head.substr(at + 12, head.find(';', at) - at - 12);
	}

	/// Sends a message.
	/// @param text It.
	void say(const std::string& text) {
		static_cast<void>(
		    connection_->send(net::encodeFrame(net::Opcode::Text, text, std::array<std::uint8_t, 4>{1, 2, 3, 4}), 5s));
	}
	/// Says hello.
	/// @param shown The session the page shows.
	/// @param more Other members of the hello.
	void hello(const std::string& shown, const json& more = json::object()) {
		json said = {{"session", shown}, {"language", "en"}, {"got", 0},     {"early", 0},
		             {"width", 800},     {"height", 600},    {"scale", 1.0}, {"dark", false}};
		said.update(more);
		say("h" + said.dump());
	}
	/// Does something in the page.
	/// @param input What.
	void act(const json& input) { say("i" + std::to_string(++count) + " " + input.dump()); }

	/// Hears messages until one of all so far does.
	/// @param wanted Which.
	/// @return Whether one came.
	bool hear(const std::function<bool(const json&)>& wanted) {
		return served_.until([&] {
			const auto received = connection_->receive(bytes_, 1ms);
			frames_.feed(bytes_);
			bytes_.clear();
			while(auto event = frames_.next()) {
				if(event->kind != net::FrameEvent::Kind::Message) continue;
				served_.seen += event->data;
				all += event->data;
				const json message = json::parse(event->data);
				if(message.contains("session")) session = message["session"].get<std::string>();
				if(message.contains("number")) say("g" + std::to_string(message["number"].get<int>()));
				if(message.contains("end")) end = message["end"].get<std::string>();
				if(wanted(message)) return true;
			}
			return received == net::tcp::Received::Closed || received == net::tcp::Received::Failed;
		}) && !closed();
	}
	/// Hears messages until all of them together hold a text.
	/// @param text The text.
	/// @return Whether they do.
	bool hearText(const std::string& text) {
		return all.contains(text) || hear([this, &text](const json&) { return all.contains(text); });
	}
	/// Whether the server closed the connection.
	/// @return true if so.
	bool closed() {
		const auto received = connection_->receive(bytes_, 1ms);
		return received == net::tcp::Received::Closed || received == net::tcp::Received::Failed;
	}

	std::string head;    ///< The answer's head.
	std::string cookie;  ///< The cookie it set, as `name=value`.
	std::string session; ///< The session's name.
	std::string all;     ///< Every message.
	std::string end;     ///< Why the server ended it.
	bool joined = false; ///< Whether it was let in.
	int count = 0;       ///< Things done.

private:
	Served& served_;                                       ///< The server.
	std::unique_ptr<net::tcp::Connection> connection_;     ///< To it.
	std::string bytes_;                                    ///< Received, not read yet.
	net::FrameReader frames_{false, std::size_t{8} << 20}; ///< Reads the messages.
};

/// The session a first page is for.
/// @param html The page.
/// @return Its name.
std::string sessionOf(const std::string& html) {
	constexpr std::string_view before = "&quot;session&quot;:&quot;";
	const std::size_t at = html.find(before);
	return at == std::string::npos
	           ? ""
			   : html.substr(at + before.size(), html.find('&', at + before.size()) - at - before.size());
}

/// The id of the element a text is in, or the element with an attribute.
/// @param html The page.
/// @param near What is in it: the text, or the attribute.
/// @return The id.
std::uint64_t idOf(const std::string& html, std::string_view near) {
	constexpr std::string_view before = "data-id=\"";
	const std::size_t at = html.rfind(before, html.find(near));
	REQUIRE(at != std::string::npos);
	return std::stoull(html.substr(at + before.size()));
}

} // namespace

TEST_CASE("web server: the first page reads without a script, in the visitor's language, and is everybody's") {
	Served served;
	const Got page = served.get();
	CHECK(page.status == 200);
	CHECK(page.body.starts_with("<!doctype html>"));
	CHECK(page.body.contains("<title>Counter</title>"));
	CHECK(page.body.contains("Add one"));
	CHECK(page.body.contains("Count 0"));
	CHECK(page.head.contains("ETag: "));
	CHECK(page.head.contains("no-cache"));
	CHECK_FALSE(page.head.contains("Set-Cookie"));
	CHECK(served.server->sessions() == 0); // a page nobody joined runs nothing

	const Got french = served.get("/", "Accept-Language: fr-CA,fr;q=0.9\r\n");
	CHECK(french.body.contains("lang=\"fr\""));
	CHECK(french.body.contains("Ajouter un"));

	const std::size_t at = page.head.find("ETag: ") + 6;
	const std::string tag = page.head.substr(at, page.head.find("\r\n", at) - at);
	const Got again = served.get("/", "If-None-Match: " + tag + "\r\n");
	CHECK(again.status == 304);
	CHECK(again.body.empty());
}

TEST_CASE("web server: nothing in a page runs or loads but what the server wrote") {
	json screen = counter();
	screen["state"]["name"] = "</style><script>alert(1)</script>\"><img src=x onerror=alert(1)>";
	Served served(screen);
	const Got page = served.get();
	CHECK_FALSE(page.body.contains("<script>"));
	CHECK_FALSE(page.body.contains("<img"));
	CHECK_FALSE(page.body.contains(" style=\""));
	const std::size_t at = page.head.find("Content-Security-Policy: ");
	const std::string policy = page.head.substr(at, page.head.find("\r\n", at) - at);
	CHECK(policy.contains("default-src 'none'"));
	CHECK(policy.contains("frame-ancestors 'none'"));
	CHECK_FALSE(policy.contains("unsafe"));
}

TEST_CASE("web server: the page's script, its fonts and nothing else can be asked for") {
	Served served;
	const Got page = served.get();
	const std::size_t at = page.body.find("src=\"/w/") + 5;
	const std::string script = page.body.substr(at, page.body.find('"', at) - at);
	const Got live = served.get(script);
	CHECK(live.status == 200);
	CHECK(live.head.contains("text/javascript"));
	CHECK(live.head.contains("immutable"));
	for(const std::string path : {"/../app/app.json", "/f/", "/f/..", "/w/x/live.js", "/app.json", "/index.screen.json",
	                              "/people", "/%2e%2e/tokens"})
		CHECK_MESSAGE(served.get(path).status == 404, path);
}

TEST_CASE("web server: a press, typing and what comes back") {
	Served served;
	const Got first = served.get();
	Page page(served);
	REQUIRE(page.joined);
	CHECK(page.head.contains("HttpOnly"));
	CHECK(page.head.contains("SameSite=Strict"));
	page.hello(sessionOf(first.body));
	REQUIRE(page.hear([](const json& message) { return message.contains("patches"); }));
	CHECK(served.server->sessions() == 1);
	CHECK_FALSE(page.all.contains("Add one")); // the page has it: only what is different comes

	const std::uint64_t button = idOf(first.body, "Add one");
	page.act({{"kind", "press"}, {"id", button}, {"x", 5}, {"y", 5}});
	page.act({{"kind", "release"}, {"id", button}, {"x", 5}, {"y", 5}});
	CHECK(page.hearText("Count 1"));

	const std::uint64_t field = idOf(first.body, "placeholder=\"Name\"");
	page.act({{"kind", "text"}, {"id", field}, {"text", "Ada"}});
	CHECK(page.hearText("You said ADA"));
	CHECK(page.all.contains("\"done\":" + std::to_string(page.count)));
}

TEST_CASE("web server: what is done before the connection arrives in order, on the element it was done on") {
	Served served;
	const Got first = served.get();
	const std::uint64_t button = idOf(first.body, "Add one");
	Page page(served);
	page.hello(sessionOf(first.body), {{"early", 6}});
	for(int i = 0; i < 3; ++i) {
		page.act({{"kind", "press"}, {"id", button}, {"x", 5}, {"y", 5}});
		page.act({{"kind", "release"}, {"id", button}, {"x", 5}, {"y", 5}});
	}
	CHECK(page.hearText("Count 3"));
}

TEST_CASE("web server: a broken connection goes on where it was, and nothing done counts twice") {
	Served served;
	const Got first = served.get();
	const std::uint64_t button = idOf(first.body, "Add one");
	std::string session, cookie;
	{
		Page page(served);
		page.hello(sessionOf(first.body));
		REQUIRE(page.hear([](const json& message) { return message.contains("patches"); }));
		page.act({{"kind", "activate"}, {"id", button}});
		REQUIRE(page.hearText("Count 1"));
		session = page.session;
		cookie = page.cookie;
	}
	served.run(50ms);
	Page back(served, cookie);
	CHECK(back.cookie.empty()); // it has one
	back.hello(session, {{"got", 1}});
	back.act({{"kind", "activate"}, {"id", button}}); // the first one again, as a script does that wasn't told
	back.act({{"kind", "activate"}, {"id", button}});
	CHECK(back.hearText("Count 2"));
	served.run(100ms);
	CHECK_FALSE(back.all.contains("Count 3"));
	CHECK(served.server->sessions() == 1);
}

TEST_CASE("web server: nobody gets another's session") {
	Served served;
	const Got first = served.get();
	const std::uint64_t field = idOf(first.body, "placeholder=\"Name\"");
	Page ada(served);
	ada.hello(sessionOf(first.body));
	REQUIRE(ada.hear([](const json& message) { return message.contains("patches"); }));
	ada.act({{"kind", "text"}, {"id", field}, {"text", "private words"}});
	REQUIRE(ada.hearText("PRIVATE WORDS"));

	Page stranger(served); // another browser, that knows the session's name
	CHECK(stranger.cookie != ada.cookie);
	stranger.hello(ada.session, {{"got", 1}});
	REQUIRE(stranger.hear([](const json& message) { return message.contains("tree"); }));
	CHECK(stranger.session != ada.session);
	CHECK_FALSE(stranger.all.contains("PRIVATE"));
	CHECK_FALSE(stranger.all.contains("private words"));
	CHECK(served.server->sessions() == 2);
	CHECK_FALSE(served.get().body.contains("private words"));
	ada.act({{"kind", "text"}, {"id", field}, {"text", "still mine"}});
	CHECK(ada.hearText("STILL MINE"));
	served.run(100ms);
	CHECK_FALSE(stranger.all.contains("STILL"));
}

TEST_CASE("web server: another site can't open the connection, nor another name lead to the server") {
	Served served;
	const Page elsewhere(served, {}, "https://elsewhere.example");
	CHECK_FALSE(elsewhere.joined);
	const Page none(served, {}, "null");
	CHECK_FALSE(none.joined);
	auto answer = std::async(std::launch::async, [&served] {
		const auto connection = net::tcp::Connection::open("127.0.0.1", served.server->port());
		std::string received;
		if(connection->send("GET / HTTP/1.1\r\nHost: rebound.example\r\nConnection: close\r\n\r\n", 5s))
			while(connection->receive(received, 10s) == net::tcp::Received::Data) {
			}
		return received;
	});
	REQUIRE(served.until([&answer] { return answer.wait_for(0s) == std::future_status::ready; }));
	const std::string refused = answer.get();
	CHECK(refused.starts_with("HTTP/1.1 4"));
	CHECK_FALSE(refused.contains("Counter"));
}

TEST_CASE("web server: what the app hides never leaves the server") {
	Served served;
	const Got first = served.get();
	static_cast<void>(served.get("/", "Accept-Language: fr\r\nUser-Agent: Mobile\r\n"));
	Page page(served);
	page.hello(sessionOf(first.body));
	REQUIRE(page.hear([](const json& message) { return message.contains("patches"); }));
	page.say("l"); // everything again
	REQUIRE(page.hear([](const json& message) { return message.contains("tree"); }));
	// Every id there could be, though the page has few: none reaches what isn't shown
	for(std::uint64_t id = 0; id < 200; ++id) {
		page.act({{"kind", "activate"}, {"id", id}});
		page.act({{"kind", "text"}, {"id", id}, {"text", "x"}});
	}
	REQUIRE(page.hear([&page](const json& message) { return message.value("done", 0) == page.count; }));
	CHECK_FALSE(served.seen.contains(secret));
	CHECK(served.seen.contains("Count"));
}

TEST_CASE("web server: what a connection sends and answers, and a service, stay on the server") {
	std::atomic<int> asked = 0;
	const affresco::test::LocalServer records([&asked](net::tcp::Connection& connection) {
		const auto request = affresco::test::readRequest(connection);
		CHECK(request.head.contains(secret)); // the app's own key goes where the operator said
		++asked;
		CHECK(connection.send(
		    affresco::test::httpResponse("200 OK", R"({"name": "Known name", "salary": "hunter2-the-secret"})"), 5s));
	});
	json screen = counter();
	screen["connections"] = {{"api",
	                          {{"url", records.origin()},
	                           {"headers", {{"X-Key", secret}}},
	                           {"operations", {{"read", {{"path", "/who"}}}}}}}};
	screen["state"]["who"] = nullptr;
	screen["state"]["ran"] = "nothing";
	json steps = json::array({{{"invoke", "shell.run"},
	                           {"with", {{"command", json::array({"echo", secret})}}},
	                           {"into", "state.ran"},
	                           {"onError", json::array({{{"set", "state.ran"}, {"to", "refused"}}})}}});
	steps.push_back({{"request", "api.read"}, {"into", "state.who"}, {"onError", json::array()}});
	screen["onLoad"] = steps;
	screen["root"]["children"][0]["children"].push_back(
	    {{"type", "label"}, {"width", 300}, {"height", 20}, {"text", "Who {{state.who ? state.who.name : '-'}}"}});
	screen["root"]["children"][0]["children"].push_back(
	    {{"type", "label"}, {"width", 300}, {"height", 20}, {"text", "Ran {{state.ran}}"}});

	const auto visit = [&](bool granted) {
		Served served(screen, {{"public", true}}, [&](AppServerOptions& options) {
			if(granted) options.app.network = {records.origin()};
		});
		const Got first = served.get();
		CHECK(first.head.contains("no-store") == granted); // one made with a connection is nobody else's
		Page page(served);
		page.hello(sessionOf(first.body));
		if(granted) CHECK((first.body.contains("Known name") || page.hearText("Known name")));
		page.say("l");
		REQUIRE(page.hear([](const json& message) { return message.contains("tree"); }));
		served.run(200ms);
		CHECK(page.all.contains("Known name") == granted);
		CHECK(page.hearText("refused"));
		CHECK_FALSE(served.seen.contains(secret));
		CHECK_FALSE(served.seen.contains(records.origin()));
	};
	visit(false);
	CHECK(asked == 0);
	visit(true);
	CHECK(asked > 0);
}

TEST_CASE("web server: what isn't the page's own script is shown the door") {
	Served served;
	std::vector<std::unique_ptr<Page>> pages;
	for(const std::string message : {"hello", "i1 {\"kind\":\"accept\"}", "h[]", ""})
		pages.emplace_back(std::make_unique<Page>(served))->say(message);
	for(const auto& page : pages) CHECK(served.until([&page] { return page->closed(); }));
	const Got first = served.get();
	Page page(served);
	page.hello(sessionOf(first.body));
	REQUIRE(page.hear([](const json& message) { return message.contains("patches"); }));
	page.say("i1 nonsense");
	static_cast<void>(page.hear([&page](const json&) { return !page.end.empty(); }));
	CHECK(page.end == "ended");
}

TEST_CASE("web server: an app that isn't public asks who it is, and keeps each person's own") {
	Served served(counter(), nullptr);
	const Got asked = served.get();
	CHECK(asked.body.contains("type=\"password\""));
	CHECK_FALSE(asked.body.contains("Count 0"));
	CHECK(asked.head.contains("no-store"));
	const Page outside(served);
	CHECK_FALSE(outside.joined);
	CHECK(served.get("/sign-in", {}, "token=wrong").status == 403);

	const Got in = served.get("/sign-in", {}, "token=token-ada");
	CHECK(in.status == 303);
	REQUIRE_FALSE(in.cookies.empty());
	CHECK(in.head.contains("HttpOnly"));
	const std::string cookies = "Cookie: " + in.cookies + "\r\n";
	const Got first = served.get("/", cookies);
	CHECK(first.body.contains("Count 0"));
	CHECK(first.head.contains("no-store"));
	CHECK_FALSE(first.head.contains("ETag"));

	Page page(served, in.cookies);
	REQUIRE(page.joined);
	page.hello(sessionOf(first.body));
	REQUIRE(page.hear([](const json& message) { return message.contains("patches"); }));
	page.act({{"kind", "activate"}, {"id", idOf(first.body, "Add one")}});
	REQUIRE(page.hearText("Count 1"));

	// Another person has another session; the same one, elsewhere, has this one
	const Got other = served.get("/sign-in", {}, "token=token-bob");
	CHECK(served.get("/", "Cookie: " + other.cookies + "\r\n").body.contains("Count 0"));
	const Got elsewhere = served.get("/sign-in", {}, "token=token-ada");
	CHECK(served.get("/", "Cookie: " + elsewhere.cookies + "\r\n").body.contains("Count 1"));

	CHECK(served.get("/sign-out", cookies, "").status == 303);
	CHECK(served.get("/", cookies).body.contains("type=\"password\""));
	static_cast<void>(page.hear([&page](const json&) { return !page.end.empty(); }));
	CHECK(page.end == "ended");
}

TEST_CASE("web server: a session that ends takes everything it had with it") {
	json screen = counter();
	screen["root"]["every"] = {{"ms", 20},
	                           {"do", json::array({{{"set", "state.ticks"}, {"to", "{{state.ticks + 1}}"}}})}};
	Served served(screen, {{"public", true}}, [](AppServerOptions& options) { options.limits.visitorTime = 0s; });
	const Got first = served.get();
	const std::size_t files = served.server->files();
	{
		Page page(served);
		page.hello(sessionOf(first.body));
		REQUIRE(page.hear([](const json& message) { return message.contains("patches"); }));
		CHECK(served.server->sessions() == 1);
	}
	CHECK(served.until([&served] { return served.server->sessions() == 0; }));
	CHECK(served.server->files() == files);
	served.run(50ms);
	CHECK(served.server->wait() >= 1s); // no timer of it is left
}

TEST_CASE("web server: one address can't have every session, nor have pages made without end") {
	json screen = counter();
	screen["models"] = {
	    {"note", {{"fields", {{"text", {{"type", "string"}}}}}}}}; // records: a page of its own for each
	Served served(screen, {{"public", true}}, [](AppServerOptions& options) {
		options.limits.sessionsEach = 3;
		options.limits.pageBurst = 6;
		options.limits.pagesPerSecond = 0.001;
	});
	std::vector<int> answers;
	for(int i = 0; i < 8; ++i) answers.push_back(served.get().status);
	CHECK(std::ranges::count(answers, 200) == 6);
	CHECK(std::ranges::count(answers, 429) == 2);
	CHECK(served.server->sessions() == 3);
	CHECK(served.get().head.contains("no-store"));
}

TEST_CASE("web server: a static app is one page, for wide displays and for phones, with no script") {
	Served served(counter(), {{"public", true}, {"render", "static"}});
	const Got page = served.get();
	CHECK(page.status == 200);
	CHECK_FALSE(page.body.contains("<script"));
	CHECK(page.body.contains("data-narrow"));
	CHECK(page.body.contains("Count 0"));
	const Page live(served);
	CHECK_FALSE(live.joined);
	CHECK(served.server->sessions() == 0);
}

// NOLINTEND(bugprone-unchecked-optional-access)
