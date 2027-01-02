/// @file
/// A server behind the proxy that holds its certificate: each of the people behind it is counted by their own address.

#include "Served.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace affresco::serving::test {

namespace {

/// Osteria as people open it, through a proxy on this machine.
struct Behind {
	Behind() {
		const ServerApp app = readApp(std::string(AFFRESCOUI_EXAMPLES) + "/osteria");
		Options options;
		options.infrastructure = laptop(folder.path, *app.program);
		options.infrastructure.listen = "127.0.0.1:0";
		options.infrastructure.entry.url = "https://osteria.test";
		options.lines = false;
		options.limits.connectionsEach = 4;
		options.given = {
		    {"staff", json::array({{{"id", "staff_leo"}, {"person", "leo"}, {"name", "Leo"}, {"role", "owner"}}})}};
		serving = std::make_unique<Serving>(app, std::move(options), usualParts());
		token = serving->signIn().give({.way = "token", .id = "leo"});
	}
	/// The lines a proxy gives a request. @param address Whose it is. @return Them.
	static std::string from(const std::string& address) { return "X-Forwarded-For: " + address + "\r\n"; }
	/// What signs somebody in. @param secret It. @return The line.
	static std::string bearer(const std::string& secret) { return "Authorization: Bearer " + secret + "\r\n"; }
	/// Puts the site's name in a request. @param request It. @return The request.
	[[nodiscard]] static std::string named(std::string request) {
		const std::size_t at = request.find("Host: ") + 6;
		return request.replace(at, request.find('\r', at) - at, "osteria.test");
	}
	/// Asks for something. @param target It. @param lines The headers. @return The answer.
	[[nodiscard]] std::string ask(const std::string& target, const std::string& lines) const {
		HttpClient client(serving->port());
		client.send(named(client.request("GET", target, lines)));
		return client.answer();
	}

	Folder folder;                    ///< Where its file is.
	std::unique_ptr<Serving> serving; ///< The server.
	std::string token;                ///< Leo's.
};

} // namespace

TEST_CASE("proxy: whoever fails to sign in behind it keeps nobody else out") {
	const Behind osteria;
	std::string last;
	for(int i = 0; i < 14; ++i)
		last = osteria.ask("/api/menu", Behind::from("203.0.113.9") + Behind::bearer("bad" + std::to_string(i)));
	CHECK_MESSAGE(last.contains(" 429 "), last);
	const std::string other = osteria.ask("/api/menu", Behind::from("198.51.100.7") + Behind::bearer("bad"));
	CHECK_MESSAGE(other.contains(" 401 "), other); // counted alone
	CHECK(osteria.ask("/api/menu", Behind::from("198.51.100.7") + Behind::bearer(osteria.token)).contains(" 200 "));
}

TEST_CASE("proxy: the connections of one address are counted apart, also the ones that stay open") {
	const Behind osteria;
	const std::uint16_t port = osteria.serving->port();
	std::vector<std::unique_ptr<HttpClient>> idle; // the proxy's own, kept for its next requests
	idle.reserve(8);
	for(int i = 0; i < 8; ++i) idle.push_back(std::make_unique<HttpClient>(port));
	CHECK(osteria.ask("/api/menu", Behind::from("198.51.100.7") + Behind::bearer(osteria.token)).contains(" 200 "));

	std::vector<std::unique_ptr<HttpClient>> open;
	const auto upgrade = [&](const std::string& address) {
		open.push_back(std::make_unique<HttpClient>(port));
		HttpClient& client = *open.back();
		client.send(Behind::named(client.request("GET", "/live",
		                                         "Connection: Upgrade\r\nUpgrade: websocket\r\n"
		                                         "Sec-WebSocket-Version: 13\r\n"
		                                         "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n" +
		                                             Behind::from(address))));
		return client.answer();
	};
	for(int i = 0; i < 4; ++i) CHECK(upgrade("203.0.113.9").contains(" 101 "));
	CHECK(upgrade("203.0.113.9").contains(" 429 "));
	CHECK(upgrade("198.51.100.7").contains(" 101 "));
	open.front()->close();
	CHECK(affresco::test::until([&] { return upgrade("203.0.113.9").contains(" 101 "); }));
}

TEST_CASE("proxy: who it may be is said by where the server is") {
	const ServerApp app = readApp(std::string(AFFRESCOUI_EXAMPLES) + "/osteria");
	Infrastructure here = infrastructureOf(app, "laptop");
	CHECK(entryOf(here).from.empty()); // nothing is in front
	here.entry.url = "https://osteria.test";
	CHECK(entryOf(here).from == std::vector<std::string>{"127.0.0.0/8", "::1"});
	here.entry.from = {"192.0.2.1"}; // said
	CHECK(entryOf(here).from == std::vector<std::string>{"192.0.2.1"});

	Infrastructure container = infrastructureOf(app, "container", "", {"/data", "/run/secrets"});
	container.entry.url = "https://osteria.test";
	container.allowRemote = true; // as the command of its image says
	const std::vector<std::string> from = entryOf(container).from;
	CHECK(std::ranges::contains(from, "172.16.0.0/12")); // a container is reached from its bridge
	CHECK(std::ranges::contains(from, "127.0.0.0/8"));
}

} // namespace affresco::serving::test
