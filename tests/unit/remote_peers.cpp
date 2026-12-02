/// @file
/// @brief Unit tests of remote peers (modules/net, RFC 0003): the token on the upgrade or in a first message, the
/// Origin allowlist, the caps, the loopback default, and connectPeer() against a PeerServer.

#include "Helpers.hpp"
#include "NetServer.hpp"
#include "websocket/WebSocketFrames.hpp"

#include <affresco/net/RemotePeers.hpp>

#include <doctest/doctest.h>

#include <array>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// throws, failing the test

using namespace affresco;
using namespace affresco::net;
using namespace std::chrono_literals;

namespace {

/// @brief Accepts the token "good" as the author "agent/test" (an obviously fake token).
class FakeVerifier final : public TokenVerifier {
public:
	/// @brief Checks a token.
	/// @param token The token.
	/// @return "agent/test" for "good", else nullopt.
	std::optional<std::string> verify(std::string_view token) override {
		if(token == "good") return "agent/test";
		return std::nullopt;
	}
};

/// @brief A raw client's upgrade: the connection and what the server answered so far.
struct RawPeer {
	std::unique_ptr<tcp::Connection> connection; ///< The socket.
	std::string answer;                          ///< The response head, and any bytes after it.
};

/// @brief Opens a connection to the server and sends an upgrade request, then reads the response head.
/// @param port The server's port.
/// @param headers Extra header lines, each ending in "\r\n".
/// @return The connection and the answer.
RawPeer upgrade(std::uint16_t port, const std::string& headers = {});

/// @brief Sends an upgrade request on a connection already open, then reads the response head.
/// @param connection The connection.
/// @param headers Extra header lines, each ending in "\r\n".
/// @return The connection and the answer.
RawPeer upgradeOn(std::unique_ptr<tcp::Connection> connection, const std::string& headers = {}) {
	RawPeer peer{std::move(connection), {}};
	REQUIRE(peer.connection);
	REQUIRE(peer.connection->send("GET /live HTTP/1.1\r\nHost: 127.0.0.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
	                              "Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n" +
	                                  headers + "\r\n",
	                              1s));
	while(peer.answer.find("\r\n\r\n") == std::string::npos)
		if(peer.connection->receive(peer.answer, 5s) != tcp::Received::Data) break;
	return peer;
}

RawPeer upgrade(std::uint16_t port, const std::string& headers) {
	return upgradeOn(tcp::Connection::open("127.0.0.1", port), headers);
}

/// @brief Reads what the server sends on a connection until it closes it.
/// @param connection The connection.
/// @param bytes Receives the bytes.
/// @return How it ended: Closed or Failed, or TimedOut when the server kept it open.
tcp::Received readToEnd(tcp::Connection& connection, std::string& bytes) {
	tcp::Received got = tcp::Received::Data;
	while(got == tcp::Received::Data) got = connection.receive(bytes, 5s);
	return got;
}

/// @brief Sends a text message as a client does (masked).
/// @param peer The peer.
/// @param message The message.
void sendText(RawPeer& peer, std::string_view message) {
	CHECK(peer.connection->send(encodeFrame(Opcode::Text, message, std::array<std::uint8_t, 4>{1, 2, 3, 4}), 1s));
}

/// @brief Reads the next frame the server sends.
/// @param peer The peer (its answer's bytes after the head are read first).
/// @return The frame, or nullopt if none came.
std::optional<FrameEvent> nextFrame(RawPeer& peer) {
	FrameReader reader(false, std::size_t{1} << 20);
	const auto end = peer.answer.find("\r\n\r\n");
	if(end != std::string::npos) peer.answer.erase(0, end + 4);
	reader.feed(peer.answer);
	peer.answer.clear();
	for(;;) {
		if(auto event = reader.next()) return event;
		std::string bytes;
		if(peer.connection->receive(bytes, 5s) != tcp::Received::Data) return std::nullopt;
		reader.feed(bytes);
	}
}

/// @brief A server on a free loopback port that keeps the peers it accepts.
struct Fixture {
	test::ThreadExecutor executor;               ///< The main thread (first: outlives the rest).
	std::vector<std::unique_ptr<Channel>> peers; ///< Accepted peers.
	std::vector<std::string> authors;            ///< Their authors.
	std::unique_ptr<PeerServer> server;          ///< The server.

	/// @brief Starts the server.
	/// @param options Its options.
	explicit Fixture(PeerServerOptions options = {}) {
		server = std::make_unique<PeerServer>(
		    executor, "127.0.0.1:0", std::make_shared<FakeVerifier>(),
		    [this](std::unique_ptr<Channel> channel, std::string author) {
			    peers.push_back(std::move(channel));
			    authors.push_back(std::move(author));
		    },
		    std::move(options));
	}
};

} // namespace

TEST_CASE("remote peers: a bearer token is accepted, and messages go both ways") {
	Fixture fixture;
	RawPeer peer = upgrade(fixture.server->port(), "Authorization: Bearer good\r\n");
	CHECK(peer.answer.starts_with("HTTP/1.1 101"));
	REQUIRE(fixture.executor.runUntil([&] { return !fixture.peers.empty(); }));
	CHECK(fixture.authors.front() == "agent/test");
	std::string received;
	fixture.peers.front()->onMessage.connect([&](const std::string& message) { received = message; });
	sendText(peer, R"({"type":"hello"})");
	CHECK(fixture.executor.runUntil([&] { return !received.empty(); }));
	CHECK(received == R"({"type":"hello"})");
	fixture.peers.front()->send(R"({"type":"welcome"})");
	const auto frame = nextFrame(peer);
	REQUIRE(frame);
	CHECK(frame->kind == FrameEvent::Kind::Message);
	CHECK(frame->data == R"({"type":"welcome"})");
}

TEST_CASE("remote peers: bad tokens and origins are refused with a reason") {
	PeerServerOptions options;
	options.allowedOrigins = {"https://studio.example.com"};
	Fixture fixture(options);
	CHECK(upgrade(fixture.server->port(), "Authorization: Bearer bad\r\n").answer.starts_with("HTTP/1.1 401"));
	CHECK(upgrade(fixture.server->port(), "Origin: https://evil.example.com\r\nAuthorization: Bearer good\r\n")
	          .answer.starts_with("HTTP/1.1 403"));
	CHECK(upgrade(fixture.server->port(), "Origin: https://studio.example.com\r\nAuthorization: Bearer good\r\n")
	          .answer.starts_with("HTTP/1.1 101"));
	CHECK(upgrade(fixture.server->port(), "Sec-WebSocket-Version: 13\r\n").answer.starts_with("HTTP/1.1 400"));
	CHECK(fixture.executor.runUntil([&] { return fixture.peers.size() == 1; }));
}

TEST_CASE("remote peers: the token may come as the first message, in time") {
	// A minute for the token (longer in a Debug or sanitizer build): a loaded machine still handles it in time; the
	// time running out is the next case
	PeerServerOptions options;
	options.authTimeout = 60s * static_cast<int>(test::timeLimit(1.0));
	Fixture fixture(options);
	RawPeer first = upgrade(fixture.server->port());
	CHECK(first.answer.starts_with("HTTP/1.1 101"));
	sendText(first, R"({"type": "auth", "token": "good"})");
	REQUIRE(fixture.executor.runUntil([&] { return !fixture.peers.empty(); }));
	CHECK(fixture.authors.front() == "agent/test");

	RawPeer wrong = upgrade(fixture.server->port());
	sendText(wrong, R"({"type": "auth", "token": "bad"})");
	auto frame = nextFrame(wrong);
	REQUIRE(frame);
	CHECK(frame->kind == FrameEvent::Kind::Close);
	// Then a known one: the wrong one, closed before it, never became a peer
	const RawPeer known = upgrade(fixture.server->port(), "Authorization: Bearer good\r\n");
	REQUIRE(fixture.executor.runUntil([&] { return fixture.peers.size() >= 2; }));
	CHECK(fixture.peers.size() == 2);
}

TEST_CASE("remote peers: a peer that sends no token is closed once its time is up") {
	PeerServerOptions options;
	options.authTimeout = 300ms;
	Fixture fixture(options);
	RawPeer silent = upgrade(fixture.server->port());
	CHECK(silent.answer.starts_with("HTTP/1.1 101"));
	auto frame = nextFrame(silent); // nothing sent: closed once the time is up
	REQUIRE(frame);
	CHECK(frame->kind == FrameEvent::Kind::Close);
	// Then a known one, by its header: the silent one, closed before it, never became a peer
	const RawPeer known = upgrade(fixture.server->port(), "Authorization: Bearer good\r\n");
	CHECK(known.answer.starts_with("HTTP/1.1 101"));
	REQUIRE(fixture.executor.runUntil([&] { return !fixture.peers.empty(); }));
	CHECK(fixture.peers.size() == 1);
}

TEST_CASE("remote peers: before its token, a peer can't send more than a token's message") {
	PeerServerOptions options;
	options.authTimeout = 5s;
	Fixture fixture(options);
	RawPeer stranger = upgrade(fixture.server->port());
	REQUIRE(stranger.answer.starts_with("HTTP/1.1 101"));
	// The header of a 1 MiB message, and a little of it: before, the server took up to maxMessageBytes from anyone
	// who could connect, and closed only once the time for the token was up (1008)
	const std::string big =
	    encodeFrame(Opcode::Text, std::string(std::size_t{1} << 20, 'x'), std::array<std::uint8_t, 4>{1, 2, 3, 4});
	CHECK(stranger.connection->send(std::string_view(big).substr(0, 14 + 64), 1s));
	auto frame = nextFrame(stranger);
	REQUIRE(frame);
	CHECK(frame->kind == FrameEvent::Kind::Close);
	CHECK(frame->code == 1009);

	RawPeer known = upgrade(fixture.server->port());
	sendText(known, R"({"type": "auth", "token": "good"})");
	REQUIRE(fixture.executor.runUntil([&] { return !fixture.peers.empty(); }));
	std::size_t received = 0;
	fixture.peers.front()->onMessage.connect([&](const std::string& message) { received = message.size(); });
	sendText(known, std::string(std::size_t{1} << 20, 'x')); // once known, the whole limit
	CHECK(fixture.executor.runUntil([&] { return received != 0; }));
	CHECK(received == std::size_t{1} << 20);
}

TEST_CASE("remote peers: connections are capped, and the server stays on the loopback") {
	PeerServerOptions options;
	options.maxPeers = 1;
	Fixture fixture(options);
	RawPeer held = upgrade(fixture.server->port(), "Authorization: Bearer good\r\n");
	CHECK(held.answer.starts_with("HTTP/1.1 101"));
	CHECK(upgrade(fixture.server->port(), "Authorization: Bearer good\r\n").answer.starts_with("HTTP/1.1 503"));

	PeerServerOptions burst;
	burst.connectionBurst = 1;
	burst.connectionsPerSecond = 0.01;
	Fixture limited(burst);
	CHECK(upgrade(limited.server->port(), "Authorization: Bearer good\r\n").answer.starts_with("HTTP/1.1 101"));
	CHECK(upgrade(limited.server->port(), "Authorization: Bearer good\r\n").answer.starts_with("HTTP/1.1 429"));

	test::ThreadExecutor executor;
	const auto verifier = std::make_shared<FakeVerifier>();
	CHECK_THROWS_AS(PeerServer(executor, "0.0.0.0:0", verifier, {}), std::runtime_error);
	CHECK_THROWS_AS(PeerServer(executor, "127.0.0.1", verifier, {}), std::runtime_error);
	CHECK_THROWS_AS(PeerServer(executor, "127.0.0.1:0", nullptr, {}), std::runtime_error);
}

TEST_CASE("remote peers: connectPeer() reaches a server with its token") {
	Fixture fixture;
	CHECK_FALSE(connectPeer(fixture.executor, "http://127.0.0.1/", "good"));
	CHECK_FALSE(connectPeer(fixture.executor, "ws://example.com/live", "good"));
	CHECK_FALSE(connectPeer(fixture.executor, "wss://example.com/live", "two words"));
	CHECK_FALSE(connectPeer(fixture.executor, "wss://example.com/live", ""));
	auto client =
	    connectPeer(fixture.executor, "ws://127.0.0.1:" + std::to_string(fixture.server->port()) + "/live", "good");
	REQUIRE(client);
	REQUIRE(fixture.executor.runUntil([&] { return !fixture.peers.empty(); }));
	CHECK(fixture.authors.front() == "agent/test");
	std::string received;
	fixture.peers.front()->onMessage.connect([&](const std::string& message) { received = message; });
	// Sent once the server's peer is heard: sent before, it could arrive in the same batch of tasks that made the peer,
	// before anything listened to it, which a loaded machine did
	client->send(R"({"type":"hello"})");
	std::string answer;
	client->onMessage.connect([&](const std::string& message) { answer = message; });
	fixture.peers.front()->send(R"({"type":"welcome"})");
	CHECK(fixture.executor.runUntil([&] { return !received.empty() && !answer.empty(); }));
	CHECK(received == R"({"type":"hello"})");
	CHECK(answer == R"({"type":"welcome"})");
}

TEST_CASE("remote peers: pings before the token don't hold the slot past its time") {
	PeerServerOptions options;
	options.authTimeout = 200ms;
	Fixture fixture(options);
	RawPeer stranger = upgrade(fixture.server->port());
	REQUIRE(stranger.answer.starts_with("HTTP/1.1 101"));
	const auto start = std::chrono::steady_clock::now();
	// 2,000 pings of the largest payload, and nothing read: before, each pong that couldn't be written cost a wait,
	// one after the other, long after the time for the token was up
	const std::string ping = encodeFrame(Opcode::Ping, std::string(125, 'p'), std::array<std::uint8_t, 4>{1, 2, 3, 4});
	std::string pings;
	for(int i = 0; i < 2000; ++i) pings += ping;
	static_cast<void>(stranger.connection->send(pings, 2s)); // may fail once the server has closed
	std::string ignored;
	tcp::Received got = tcp::Received::Data;
	while(got == tcp::Received::Data && std::chrono::steady_clock::now() - start < 5s) {
		ignored.clear();
		got = stranger.connection->receive(ignored, 1s);
	}
	CHECK(got != tcp::Received::Data); // the server closed the connection
	CHECK(got != tcp::Received::TimedOut);
	CHECK(std::chrono::steady_clock::now() - start < 5s);
	fixture.executor.runFor(50ms);
	CHECK(fixture.peers.empty());
}

TEST_CASE("remote peers: messages that arrive faster than they are handled close the peer") {
	Fixture fixture;
	RawPeer peer = upgrade(fixture.server->port(), "Authorization: Bearer good\r\n");
	REQUIRE(peer.answer.starts_with("HTTP/1.1 101"));
	REQUIRE(fixture.executor.runUntil([&] { return !fixture.peers.empty(); }));
	std::size_t received = 0;
	int closed = 0;
	fixture.peers.front()->onMessage.connect([&](const std::string&) { ++received; });
	fixture.peers.front()->onClosed.connect([&] { ++closed; });
	// 5,000 messages at once, while the main thread runs nothing: each one waits there as a task
	const std::string message = encodeFrame(Opcode::Text, "{}", std::array<std::uint8_t, 4>{1, 2, 3, 4});
	std::string messages;
	for(int i = 0; i < 5000; ++i) messages += message;
	CHECK(peer.connection->send(messages, 2s));
	const auto frame = nextFrame(peer);
	REQUIRE(frame);
	CHECK(frame->kind == FrameEvent::Kind::Close);
	CHECK(frame->code == 1008);
	CHECK(fixture.executor.runUntil([&] { return closed != 0; }));
	fixture.executor.runFor(50ms);
	CHECK(received == 4096); // every task posted for a message ran: no more than the bound were posted
	CHECK(closed == 1);
}

TEST_CASE("remote peers: unhandled messages that add up past 64 MiB close the peer") {
	Fixture fixture;
	RawPeer peer = upgrade(fixture.server->port(), "Authorization: Bearer good\r\n");
	REQUIRE(peer.answer.starts_with("HTTP/1.1 101"));
	REQUIRE(fixture.executor.runUntil([&] { return !fixture.peers.empty(); }));
	std::size_t received = 0;
	int closed = 0;
	fixture.peers.front()->onMessage.connect([&](const std::string&) { ++received; });
	fixture.peers.front()->onClosed.connect([&] { ++closed; });
	// 65 messages of 1 MiB, far fewer than the count bound, while the main thread runs nothing: 64 are held and the
	// 65th closes the peer. None follows it, so the server closes with nothing left unread: a byte unread at the close
	// would make Windows reset the connection and drop the Close frame before the test reads it
	const std::string message =
	    encodeFrame(Opcode::Text, std::string(std::size_t{1} << 20, 'x'), std::array<std::uint8_t, 4>{1, 2, 3, 4});
	for(int i = 0; i < 65; ++i)
		if(!peer.connection->send(message, 2s)) break; // fails once the server has closed
	const auto frame = nextFrame(peer);
	REQUIRE(frame);
	CHECK(frame->kind == FrameEvent::Kind::Close);
	CHECK(frame->code == 1008);
	CHECK(fixture.executor.runUntil([&] { return closed != 0; }));
	fixture.executor.runFor(50ms);
	CHECK(received == 64); // 64 MiB were held; the next message closed the peer
	CHECK(closed == 1);
}

TEST_CASE("remote peers: past the rate, an address is told once, and the next connections are closed at once") {
	PeerServerOptions options;
	options.connectionBurst = 1;
	options.connectionsPerSecond = 0.01; // no connection comes back within the test
	Fixture fixture(options);
	// The good peer's connection comes first and takes the address's one connection; it sends its request last.
	auto good = tcp::Connection::open("127.0.0.1", fixture.server->port());
	REQUIRE(good);
	std::vector<std::unique_ptr<tcp::Connection>> refused;
	for(int i = 0; i < 50; ++i) {
		refused.push_back(tcp::Connection::open("127.0.0.1", fixture.server->port()));
		REQUIRE(refused.back());
	}
	int answered = 0;
	int closed = 0;
	for(const auto& connection : refused) { // none sends a byte: before, each held the acceptor for its whole wait
		std::string bytes;
		const tcp::Received end = readToEnd(*connection, bytes);
		if(bytes.starts_with("HTTP/1.1 429")) ++answered;
		else if(bytes.empty() && end != tcp::Received::TimedOut) ++closed;
	}
	CHECK(answered == 1);
	CHECK(closed == 49);
	const RawPeer peer = upgradeOn(std::move(good), "Authorization: Bearer good\r\n");
	CHECK(peer.answer.starts_with("HTTP/1.1 101"));
	CHECK(fixture.executor.runUntil([&] { return fixture.peers.size() == 1U; }));
}

// NOLINTEND(bugprone-unchecked-optional-access)
