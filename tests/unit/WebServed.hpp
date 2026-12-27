#pragma once

/// @file
/// An app served over the web on the loopback, for the unit tests: a server on the test's own turns, and a page's
/// script joined to it.

#include "AppServer.hpp"
#include "HistoryFiles.hpp"
#include "MainLoop.hpp"
#include "NetServer.hpp"
#include "Tcp.hpp"
#include "websocket/WebSocketFrames.hpp"

#include <affresco/core/Json.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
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

namespace affresco::test::web {

using namespace affresco::server;
using namespace std::chrono_literals;

/// What must never leave the server in the app of these tests.
inline constexpr std::string_view secret = "hunter2-the-secret";

/// The app: a counter, a field whose text it shows in capitals, and secrets in places nobody sees.
/// @return Its screen.
inline json counter() {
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
inline std::filesystem::path writeApp(const std::filesystem::path& folder, const json& screen, const json& web) {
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

	/// Hears messages until one is as wanted.
	/// @param wanted Which.
	/// @return Whether one came.
	bool hear(const std::function<bool(const json&)>& wanted) {
		return served_.until([&] { return read(wanted) || broken_; }) && !closed();
	}
	/// Hears messages until something holds.
	/// @param done What.
	/// @return Whether it does.
	bool hearUntil(const std::function<bool()>& done) {
		static_cast<void>(served_.until([&] {
			static_cast<void>(read([](const json&) { return false; }));
			return done() || broken_;
		}));
		return done();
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

	std::vector<std::string> engine;                  ///< Every message for the engine.
	std::function<void(const std::string&)> onEngine; ///< Told of each.

private:
	/// Reads what came.
	/// @param wanted Which message ends it.
	/// @return Whether that one came.
	bool read(const std::function<bool(const json&)>& wanted) {
		const auto received = connection_->receive(bytes_, 1ms);
		broken_ = received == net::tcp::Received::Closed || received == net::tcp::Received::Failed;
		frames_.feed(bytes_);
		bytes_.clear();
		while(auto event = frames_.next()) {
			if(event->kind != net::FrameEvent::Kind::Message) continue;
			served_.seen += event->data;
			if(event->data.starts_with('e')) { // for the engine
				engine.push_back(event->data);
				if(onEngine) onEngine(event->data);
				continue;
			}
			all += event->data;
			const json message = json::parse(event->data);
			if(message.contains("session")) session = message["session"].get<std::string>();
			if(message.contains("number")) say("g" + std::to_string(message["number"].get<int>()));
			if(message.contains("end")) end = message["end"].get<std::string>();
			if(wanted(message)) return true;
		}
		return false;
	}

	Served& served_;                                       ///< The server.
	std::unique_ptr<net::tcp::Connection> connection_;     ///< To it.
	std::string bytes_;                                    ///< Received, not read yet.
	bool broken_ = false;                                  ///< The connection is over.
	net::FrameReader frames_{false, std::size_t{8} << 20}; ///< Reads the messages.
};

/// The session a first page is for.
/// @param html The page.
/// @return Its name.
inline std::string sessionOf(const std::string& html) {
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
inline std::uint64_t idOf(const std::string& html, std::string_view near) {
	constexpr std::string_view before = "data-id=\"";
	const std::size_t at = html.rfind(before, html.find(near));
	REQUIRE(at != std::string::npos);
	return std::stoull(html.substr(at + before.size()));
}

} // namespace affresco::test::web

// NOLINTEND(bugprone-unchecked-optional-access)
