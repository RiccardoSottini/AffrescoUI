/// @file
/// @brief Unit tests of the network module's parsers: URLs and the origin allowlist, HTTP headers, server-sent events,
/// lines, and WebSocket frames.

#include "http/Http.hpp"
#include "http/Streams.hpp"
#include "websocket/WebSocketFrames.hpp"

#include <affresco/net/Client.hpp>
#include <affresco/net/Url.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <format>
#include <vector>

using namespace affresco;
using namespace affresco::net;

TEST_CASE("net: URLs are parsed, and only allowed origins are reached") {
	auto url = parseUrl("https://API.example.com/v1/items?q=1");
	REQUIRE(url);
	CHECK(url->host == "api.example.com");
	CHECK(url->port == 443);
	CHECK(url->target == "/v1/items?q=1");
	CHECK(url->origin() == "https://api.example.com");
	CHECK_FALSE(parseUrl("https://user@example.com/"));
	CHECK_FALSE(parseUrl("ftp://example.com/"));
	CHECK_FALSE(parseUrl("https://example.com:99999/"));
	CHECK(isLoopback("127.0.0.1"));
	CHECK(isLoopback("localhost"));
	CHECK_FALSE(isLoopback("example.com"));
	CHECK(isSignInPage("https://id.example.com/authorize?state=x"));
	CHECK(isSignInPage("http://127.0.0.1:8080/authorize"));
	CHECK(isSignInPage("http://localhost/authorize"));
	CHECK_FALSE(isSignInPage("http://localhost.example.com/authorize")); // only starts like the loopback
	CHECK_FALSE(isSignInPage("http://127.0.0.1.example.com/"));
	CHECK_FALSE(isSignInPage("http://id.example.com/authorize"));
	CHECK_FALSE(isSignInPage("file:///etc/passwd"));

	OriginAllowlist allowlist;
	CHECK_FALSE(allowlist.allow("https://api.example.com"));
	CHECK_FALSE(allowlist.allow("https://*.cdn.example.com"));
	CHECK(allowlist.allow("https://example.com/path"));
	CHECK_FALSE(allowlist.allow("http://example.com"));
	CHECK(allowlist.allow("https://*.com"));       // a whole top-level domain
	CHECK(allowlist.allow("https://*.localhost")); // a single label
	CHECK_FALSE(allowlist.check("https://api.example.com/x"));
	CHECK_FALSE(allowlist.check("wss://api.example.com/socket"));
	CHECK_FALSE(allowlist.check("https://eu.cdn.example.com/x"));
	CHECK(allowlist.check("https://cdn.example.com/x"));
	CHECK(allowlist.check("https://api.example.com:8443/x"));
	CHECK(allowlist.check("https://other.example.com/"));
	CHECK(allowlist.check("http://example.com/")); // plain http only to the loopback
	CHECK(encodeSegment("a b/c") == "a%20b%2Fc");
	for(const char* text : {"https://api.example.com/x", "https://eu.cdn.example.com/x", "https://cdn.example.com/x",
	                        "http://example.com/", "http://127.0.0.1:8080/", "wss://api.example.com/socket"}) {
		const auto parsed = parseUrl(text);
		REQUIRE(parsed);
		if(parsed)
			CHECK_MESSAGE(allowlist.check(*parsed) == allowlist.check(text), text); // the same answer, parsed once
	}
}

TEST_CASE("net: response headers are parsed and bounded") {
	CHECK(parseStatusLine("HTTP/1.1 204 No Content") == 204);
	CHECK_FALSE(parseStatusLine("HTTP/1.1 abc"));
	CHECK_FALSE(parseStatusLine("SSH-2.0"));
	auto header = parseHeaderLine("Content-Type:  text/plain ");
	REQUIRE(header);
	CHECK(header->first == "content-type");
	CHECK(header->second == "text/plain");
	CHECK_FALSE(parseHeaderLine("no colon"));
	CHECK(parseRetryAfter("3") == std::chrono::milliseconds{3000});
	CHECK_FALSE(parseRetryAfter("-1"));
	CHECK(hasToken("keep-alive, Upgrade", "upgrade"));
	CHECK_FALSE(hasToken("upgraded", "upgrade"));
	auto block = parseHeaderBlock("HTTP/1.1 101 Switching\r\nUpgrade: websocket\r\n\r\n");
	REQUIRE(block);
	CHECK(block->firstLine == "HTTP/1.1 101 Switching");
	CHECK(findHeader(block->headers, "upgrade") == "websocket");
}

TEST_CASE("net: request headers that the transport sets are refused") {
	CHECK_FALSE(checkHeaders({{"Accept", "application/json"}, {"X-Request-Id", "7"}}));
	CHECK(checkHeaders({{"Host", "example.com"}}));
	CHECK(checkHeaders({{"Content-Length", "3"}}));
	CHECK(checkHeaders({{"Sec-WebSocket-Key", "x"}}));
	CHECK(checkHeaders({{"Proxy-Authorization", "x"}}));
	CHECK(checkHeaders({{"X-Split", "a\r\nInjected: 1"}}));
	CHECK(checkHeaders({{"Bad Name", "x"}}));
	network::Headers many(101, {"X-A", "1"});
	CHECK(checkHeaders(many));
}

TEST_CASE("net: server-sent events are read across chunks, and bounded") {
	std::vector<network::StreamEvent> events;
	EventStreamParser parser(64, [&](network::StreamEvent event) { events.push_back(std::move(event)); });
	CHECK(parser.feed(": a comment\ndata: one\nda"));
	CHECK(parser.feed("ta: two\r"));
	CHECK(parser.feed("\n\r\nevent: update\nid: 7\ndata:{\"n\":1}\n\nretry: 5\n\n"));
	REQUIRE(events.size() == 2);
	CHECK(events[0].type == "message");
	CHECK(events[0].data == "one\ntwo");
	CHECK(events[1].type == "update");
	CHECK(events[1].id == "7");
	CHECK(events[1].data == "{\"n\":1}");
	CHECK_FALSE(parser.feed("data: " + std::string(100, 'x') + "\n"));
}

TEST_CASE("net: line streams deliver each line, and the last one at the end") {
	std::vector<std::string> lines;
	LineStreamParser parser(16, [&](network::StreamEvent event) { lines.push_back(event.data); });
	CHECK(parser.feed("{\"a\":1}\n{\"b\""));
	CHECK(parser.feed(":2}\r\n\n{\"c\":3}"));
	parser.finish();
	CHECK(lines == std::vector<std::string>{"{\"a\":1}", "{\"b\":2}", "{\"c\":3}"});
	CHECK_FALSE(parser.feed(std::string(20, 'x')));
}

TEST_CASE("net: SHA-1 matches the standard's examples, over one block and many") {
	const auto hex = [](std::string_view bytes) {
		std::string text;
		for(const auto byte : sha1(bytes)) text += std::format("{:02x}", byte);
		return text;
	};
	CHECK(hex("") == "da39a3ee5e6b4b0d3255bfef95601890afd80709");
	CHECK(hex("abc") == "a9993e364706816aba3e25717850c26c9cd0d89d");
	CHECK(hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
	      "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
	CHECK(hex(std::string(1000000, 'a')) == "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
}

TEST_CASE("net: WebSocket frames round-trip, fragments join, and limits close") {
	CHECK(acceptKey("dGhlIHNhbXBsZSBub25jZQ==") == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo="); // RFC 6455's example
	CHECK(base64("hi") == "aGk=");

	FrameReader server(true, 1024);
	server.feed(encodeFrame(Opcode::Text, "hello", std::array<std::uint8_t, 4>{1, 2, 3, 4}));
	server.feed(encodeFrame(Opcode::Ping, "p", std::array<std::uint8_t, 4>{9, 9, 9, 9}));
	auto message = server.next();
	REQUIRE(message);
	CHECK(message->kind == FrameEvent::Kind::Message);
	CHECK(message->data == "hello");
	auto ping = server.next();
	REQUIRE(ping);
	CHECK(ping->kind == FrameEvent::Kind::Ping);
	CHECK_FALSE(server.next());

	FrameReader unmaskedToServer(true, 1024);
	unmaskedToServer.feed(encodeFrame(Opcode::Text, "x"));
	auto error = unmaskedToServer.next();
	REQUIRE(error);
	CHECK(error->kind == FrameEvent::Kind::Error);

	FrameReader client(false, 8);
	client.feed(encodeFrame(Opcode::Text, std::string(9, 'x')));
	auto tooLarge = client.next();
	REQUIRE(tooLarge);
	CHECK(tooLarge->kind == FrameEvent::Kind::Error);
	CHECK(tooLarge->code == 1009);

	FrameReader close(false, 64);
	close.feed(encodeFrame(Opcode::Close, closePayload(1001, "bye")));
	auto closing = close.next();
	REQUIRE(closing);
	CHECK(closing->kind == FrameEvent::Kind::Close);
	CHECK(closing->code == 1001);

	CHECK(isUtf8("caffè"));
	CHECK_FALSE(isUtf8("\xc3"));
	CHECK_FALSE(isUtf8("\xed\xa0\x80")); // a surrogate
}

namespace {

/// @brief Reads every event from bytes, fed to a fresh reader whole or in pieces of a given size.
/// @param bytes The frames.
/// @param expectMasked Whether the reader is on the server side.
/// @param piece The size of each piece fed, or 0 to feed them whole.
/// @param buffered Receives the bytes still held at the end.
/// @return The events, in order.
std::vector<FrameEvent> readAll(std::string_view bytes, bool expectMasked, std::size_t piece, std::size_t& buffered) {
	FrameReader reader(expectMasked, std::size_t{8} << 20);
	std::vector<FrameEvent> events;
	const std::size_t step = piece == 0 ? bytes.size() : piece;
	for(std::size_t at = 0; at < bytes.size(); at += step) {
		reader.feed(bytes.substr(at, step));
		while(auto event = reader.next()) events.push_back(std::move(*event));
	}
	buffered = reader.buffered();
	return events;
}

/// @brief Whether two lists of events are the same, event by event.
/// @param left One list.
/// @param right The other.
bool sameEvents(const std::vector<FrameEvent>& left, const std::vector<FrameEvent>& right) {
	return std::ranges::equal(left, right, [](const FrameEvent& a, const FrameEvent& b) {
		return a.kind == b.kind && a.data == b.data && a.code == b.code;
	});
}

/// @brief Checks that a burst of 400,000 small text frames, then a ping, a fragmented message and a close followed by
/// bytes that are never read, gives the same events fed whole and fed in 7-byte pieces.
/// @param expectMasked Whether the frames go to the server side (masked) or to the client side.
void checkBurst(bool expectMasked) {
	constexpr std::size_t count = 400'000;
	const auto mask = expectMasked ? std::optional(std::array<std::uint8_t, 4>{7, 1, 8, 2}) : std::nullopt;
	std::string bytes;
	bytes.reserve(count * 10);
	for(std::size_t i = 0; i < count; ++i) bytes += encodeFrame(Opcode::Text, "hi", mask);
	bytes += encodeFrame(Opcode::Ping, "p", mask);
	std::string first = encodeFrame(Opcode::Text, "ab", mask);
	first[0] = static_cast<char>(first[0] & 0x7f); // not final: a continuation ends the message
	bytes += first + encodeFrame(Opcode::Continuation, "cd", mask);
	bytes += encodeFrame(Opcode::Close, closePayload(1000, "done"), mask);
	const std::size_t afterClose = 5;
	bytes += std::string(afterClose, 'x');

	std::size_t wholeLeft = 0;
	std::size_t cutLeft = 0;
	const auto whole = readAll(bytes, expectMasked, 0, wholeLeft);
	const auto cut = readAll(bytes, expectMasked, 7, cutLeft);
	REQUIRE(whole.size() == count + 3);
	CHECK(std::ranges::all_of(whole.begin(), whole.begin() + count, [](const FrameEvent& event) {
		return event.kind == FrameEvent::Kind::Message && event.data == "hi";
	}));
	CHECK(whole[count].kind == FrameEvent::Kind::Ping);
	CHECK(whole[count + 1].data == "abcd");
	CHECK(whole[count + 2].kind == FrameEvent::Kind::Close);
	CHECK(whole[count + 2].code == 1000);
	CHECK(sameEvents(whole, cut));
	CHECK(wholeLeft == afterClose); // nothing is read after a close
	CHECK(cutLeft == afterClose);
}

} // namespace

TEST_CASE("net: a burst of small frames is read in one pass") {
	SUBCASE("server side") { checkBurst(true); }
	SUBCASE("client side") { checkBurst(false); }

	FrameReader reader(false, 1024);
	for(int i = 0; i < 1000; ++i) reader.feed(encodeFrame(Opcode::Text, "hi"));
	for(int i = 0; i < 1000; ++i) REQUIRE(reader.next());
	CHECK_FALSE(reader.next());
	CHECK(reader.buffered() == 0);
	reader.feed(encodeFrame(Opcode::Text, "again").substr(0, 3)); // a frame cut short waits for the rest
	CHECK_FALSE(reader.next());
	CHECK(reader.buffered() == 3);
	reader.feed(encodeFrame(Opcode::Text, "again").substr(3));
	const auto again = reader.next();
	REQUIRE(again);
	if(again) CHECK(again->data == "again");
	CHECK(reader.buffered() == 0);
}
