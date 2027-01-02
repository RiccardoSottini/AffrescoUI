/// @file
/// The request reader: requests whole and in pieces, and those that two readers could understand in two ways.

#include <affresco/http/RequestReader.hpp>

#include <doctest/doctest.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::http {
namespace {

using namespace std::string_view_literals;
using State = RequestReader::State; ///< How far a request is.

/// What a reader makes of some bytes: each request on a line, then the status of a refusal.
/// @param bytes The bytes.
/// @param step How many come at once.
/// @param limits How long a request may be.
/// @param most The longest body.
/// @return It.
std::string readAll(std::string_view bytes, std::size_t step, const RequestLimits& limits = {}, std::size_t most = 64) {
	RequestReader reader(limits);
	std::string said;
	const auto goOn = [&] {
		for(;;) {
			if(reader.state() == State::Asked) reader.takeBody(most);
			if(reader.state() != State::Whole) return;
			const Request request = reader.take();
			said += request.method + " " + request.path + "?" + request.query + " " + request.host + " [" +
			        request.body + "]\n";
		}
	};
	for(std::size_t at = 0; at < bytes.size(); at += step) {
		reader.feed(bytes.substr(at, step));
		goOn();
	}
	if(reader.state() == State::Refused) said += std::to_string(reader.status());
	return said;
}

/// The status a request is refused with.
/// @param bytes The request.
/// @return It; 0 if it isn't refused.
int refusal(std::string_view bytes) {
	const std::string whole = readAll(bytes, bytes.size());
	CHECK(readAll(bytes, 1) == whole); // the pieces it comes in say nothing
	const std::size_t last = whole.rfind('\n') + 1;
	return last == whole.size() ? 0 : std::stoi(whole.substr(last));
}

/// A request with some more header lines.
/// @param lines They, each with its line break.
/// @param body What follows the head.
/// @param method The method.
/// @return It.
std::string post(const std::string& lines, const std::string& body = {}, const std::string& method = "POST") {
	return method + " /a HTTP/1.1\r\nHost: x\r\n" + lines + "\r\n" + body;
}

TEST_CASE("http reader: requests one after another, in any pieces") {
	const std::string bytes = "GET /a/b?q=1&r HTTP/1.1\r\nHost: Shop.Example:80\r\nX-One:  two \r\n\r\n"
	                          "POST /p HTTP/1.1\r\nhost: x\r\nContent-Length: 5\r\n\r\nhello"
	                          "PUT /c HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: Chunked\r\n\r\n3\r\nabc\r\n"
	                          "0a\r\n0123456789\r\n0\r\n\r\n"
	                          "DELETE /d HTTP/1.1\r\nHost: x\r\n\r\n";
	const std::string expected = "GET /a/b?q=1&r shop.example:80 []\nPOST /p? x [hello]\nPUT /c? x [abc0123456789]\n"
	                             "DELETE /d? x []\n";
	for(const std::size_t step : {std::size_t{1}, std::size_t{2}, std::size_t{7}, bytes.size()})
		CHECK(readAll(bytes, step) == expected);
}

TEST_CASE("http reader: headers and what they say") {
	RequestReader reader;
	CHECK_FALSE(reader.begun());
	reader.feed("GET /live HTTP/1.1\r\nHost: x\r\nX-One:\t two words \r\nConnection: keep-alive, Upgrade\r\n"
	            "Upgrade: WebSocket\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n"
	            "frames");
	REQUIRE(reader.state() == State::Asked);
	CHECK(reader.request().header("x-one") == "two words");
	CHECK(reader.request().webSocketKey == "dGhlIHNhbXBsZSBub25jZQ==");
	CHECK(reader.takeBody(0) == State::Whole);
	CHECK(reader.takeRest() == "frames");

	RequestReader closing;
	closing.feed(
	    "POST / HTTP/1.1\r\nHost: x\r\nConnection: close\r\nExpect: 100-continue\r\nContent-Length: 2\r\n\r\n");
	CHECK_FALSE(closing.request().keepAlive);
	CHECK(closing.waitsToSend());
	CHECK(closing.takeBody(2) == State::Body);
	CHECK(closing.feed("ok") == State::Whole);
}

TEST_CASE("http reader: nothing hides in a request") {
	const std::string chunked = "Transfer-Encoding: chunked\r\n";
	// The body's length said twice, or in a way that somebody else may read otherwise
	CHECK(refusal(post("Content-Length: 3\r\n" + chunked, "abc")) == 400);
	CHECK(refusal(post("Content-Length: 3\r\nContent-Length: 3\r\n", "abc")) == 400);
	for(const std::string length : {"+3", "-1", "3, 3", "0x3", "3 3", "", "99999999999999999999999"})
		CHECK_MESSAGE(refusal(post("Content-Length: " + length + "\r\n", "abc")) == 400, length);
	CHECK(refusal(post("Transfer-Encoding: gzip, chunked\r\n")) == 501);
	CHECK(refusal(post("Transfer-Encoding: identity\r\n")) == 501);
	CHECK(refusal(post(chunked + chunked)) == 400);
	CHECK(refusal(post("Transfer-Encoding : chunked\r\n")) == 400);
	CHECK(refusal(post("Transfer-Encoding: \x0b"
	                   "chunked\r\n")) == 400);
	CHECK(refusal(post("Content-Length: 1\r\n", "a", "GET")) == 400);
	CHECK(refusal(post(chunked, "0\r\n\r\n", "GET")) == 400);
	// Chunks
	for(const std::string body :
	    {"3;x=1\r\nabc\r\n0\r\n\r\n", "+3\r\nabc\r\n0\r\n\r\n", "0x3\r\nabc\r\n0\r\n\r\n", "g\r\n", "\r\n",
	     "3\nabc\r\n0\r\n\r\n", "3\r\nabcd\r\n0\r\n\r\n", "3\r\nabc\n0\r\n\r\n", "0\r\nX: y\r\n\r\n",
	     "0000000001\r\na\r\n0\r\n\r\n", " 1\r\na"})
		CHECK_MESSAGE(refusal(post(chunked, body)) == 400, body);
	// Lines
	CHECK(refusal("GET / HTTP/1.1\nHost: x\n\n") == 400);
	CHECK(refusal("GET / HTTP/1.1\r\nHost: x\nX: y\r\n\r\n") == 400);
	CHECK(refusal("GET / HTTP/1.1\r\nHost: x\r\n folded\r\n\r\n") == 400);
	CHECK(refusal("GET / HTTP/1.1\r\nHost: x\r\nX: a\rb\r\n\r\n") == 400);
	CHECK(refusal("GET / HTTP/1.1\r\nHost: x\r\nX: a\0b\r\n\r\n"sv) == 400);
	CHECK(refusal("\r\nGET / HTTP/1.1\r\nHost: x\r\n\r\n") == 400);
	CHECK(refusal("GET / HTTP/1.1\r\nHost: x\r\nno colon\r\n\r\n") == 400);
	CHECK(refusal("GET / HTTP/1.1\r\nHost: x\r\n: empty\r\n\r\n") == 400);
}

TEST_CASE("http reader: the request line and the host") {
	CHECK(refusal("GET / HTTP/1.0\r\nHost: x\r\n\r\n") == 505);
	CHECK(refusal("GET / HTTP/2.0\r\nHost: x\r\n\r\n") == 400);
	CHECK(refusal("GET  / HTTP/1.1\r\nHost: x\r\n\r\n") == 400);
	CHECK(refusal("GET http://x/ HTTP/1.1\r\nHost: x\r\n\r\n") == 400);
	CHECK(refusal("GET /a#b HTTP/1.1\r\nHost: x\r\n\r\n") == 400);
	CHECK(refusal("GET /\xC3\xA9 HTTP/1.1\r\nHost: x\r\n\r\n") == 400);
	CHECK(refusal("TRACE / HTTP/1.1\r\nHost: x\r\n\r\n") == 501);
	CHECK(refusal("CONNECT x:1 HTTP/1.1\r\nHost: x\r\n\r\n") == 400);
	CHECK(refusal("GET / HTTP/1.1\r\n\r\n") == 400);
	CHECK(refusal("GET / HTTP/1.1\r\nHost: x\r\nHost: y\r\n\r\n") == 400);
	CHECK(refusal("GET / HTTP/1.1\r\nHost: x/y\r\n\r\n") == 400);
	CHECK(refusal("GET / HTTP/1.1\r\nHost: x@y\r\n\r\n") == 400);
	CHECK(refusal(post("Expect: 200-ok\r\n")) == 417);
}

TEST_CASE("http reader: limits") {
	const RequestLimits limits{.targetBytes = 16, .headBytes = 120, .headers = 3};
	const auto read = [&limits](const std::string& bytes) {
		const std::string whole = readAll(bytes, bytes.size(), limits, 8);
		CHECK(readAll(bytes, 1, limits, 8) == whole);
		return whole;
	};
	CHECK(read("GET /" + std::string(16, 'a') + " HTTP/1.1\r\nHost: x\r\n\r\n") == "414");
	CHECK(read("GET / HTTP/1.1\r\nHost: x\r\nA: 1\r\nB: 1\r\n\r\n") == "GET /? x []\n");
	CHECK(read("GET / HTTP/1.1\r\nHost: x\r\nA: 1\r\nB: 1\r\nC: 1\r\n\r\n") == "431");
	CHECK(read("GET / HTTP/1.1\r\nHost: x\r\nA: " + std::string(100, 'a') + "\r\n\r\n") == "431");
	CHECK(read(std::string(121, 'a')) == "431"); // no line at all
	CHECK(read(post("Content-Length: 8\r\n", "12345678")) == "POST /a? x [12345678]\n");
	CHECK(read(post("Content-Length: 9\r\n", "123456789")) == "413");
	CHECK(read(post("Transfer-Encoding: chunked\r\n", "4\r\n1234\r\n5\r\n12345\r\n0\r\n\r\n")) == "413");
	CHECK(read(post("Transfer-Encoding: chunked\r\n", "ffffffff\r\n")) == "413");
}

} // namespace
} // namespace affresco::http
