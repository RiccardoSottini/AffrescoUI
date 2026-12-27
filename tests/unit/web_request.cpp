/// @file
/// Unit tests of what a served app's web server reads from strangers (apps/server): a request's head, a form, a
/// cookie, the languages a browser asks for, and the messages of a page's script; and of the files it makes.

#include "HttpRequest.hpp"
#include "PageMessage.hpp"
#include "WebFiles.hpp"
#include "io/Stb.hpp"

#include <doctest/doctest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// throws, failing the test

using namespace affresco::server;

namespace {

/// The status a request with some headers is refused with.
/// @param headers The headers, each line ending with "\r\n".
/// @param line Its request line.
/// @return The status; 0 when it may go on.
int statusOf(const std::string& headers, const std::string& line = "GET / HTTP/1.1") {
	return parseRequest(line + "\r\n" + headers + "\r\n").status;
}

} // namespace

TEST_CASE("web request: a browser's request is read") {
	const HttpRequest request =
	    parseRequest("GET /a%20b?c=d&e HTTP/1.1\r\nHost: LocalHost:7420\r\n"
		             "User-Agent: Mozilla Mobile\r\nAccept-Language: fr-CA,fr;q=0.9,en;q=0.8\r\n"
		             "Accept-Encoding: gzip, deflate, br\r\nCookie: a=1; affresco-7420=xyz\r\n"
		             "Sec-CH-UA-Mobile: ?1\r\nIf-None-Match: \"abc\"\r\n\r\n");
	CHECK(request.status == 0);
	CHECK(request.method == "GET");
	CHECK(request.path == "/a%20b"); // as it was sent: nothing is decoded, so nothing is decoded twice
	CHECK(request.query == "c=d&e");
	CHECK(request.host == "localhost:7420");
	CHECK(cookieNamed(request.cookies, "affresco-7420") == "xyz");
	CHECK(request.mobile == true);
	CHECK(request.knownTag == "\"abc\"");
	CHECK(request.encodings == std::vector<std::string>{"gzip", "deflate", "br"});
	CHECK_FALSE(request.hasOrigin);
	CHECK_FALSE(request.upgrade);
	CHECK(request.keepAlive);
}

TEST_CASE("web request: what could mean two things is refused") {
	const std::string host = "Host: localhost\r\n";
	CHECK(statusOf(host) == 0);
	CHECK(statusOf("") != 0);                                                                // no host
	CHECK(statusOf(host + host) != 0);                                                       // two
	CHECK(statusOf(host + "Transfer-Encoding: chunked\r\n", "POST /sign-in HTTP/1.1") != 0); // smuggling
	CHECK(statusOf(host + "Content-Length: 5\r\nContent-Length: 6\r\n", "POST /sign-in HTTP/1.1") != 0);
	CHECK(statusOf(host + "Content-Length: +5\r\n", "POST /sign-in HTTP/1.1") != 0);
	CHECK(statusOf(host + "Content-Length: 99999999\r\n", "POST /sign-in HTTP/1.1") != 0);
	CHECK(statusOf(host + "Bad Name: x\r\n") != 0);
	CHECK(statusOf(host + " folded: x\r\n") != 0);
	CHECK(statusOf(host + std::string("X: a\0b\r\n", 8)) != 0);
	CHECK(statusOf(host, "DELETE / HTTP/1.1") != 0);
	CHECK(statusOf(host, "GET http://elsewhere/ HTTP/1.1") != 0);
	CHECK(statusOf(host, "GET / HTTP/3.0") != 0);
	CHECK(statusOf(host, "GET /" + std::string(3000, 'a') + " HTTP/1.1") != 0);
	std::string many = host;
	for(int i = 0; i < 200; ++i) many += "X-" + std::to_string(i) + ": 1\r\n";
	CHECK(statusOf(many) != 0);
}

TEST_CASE("web request: a cookie that is there twice is nobody's") {
	CHECK(cookieNamed("a=1; b=2", "b") == "2");
	CHECK(cookieNamed("a=1; b=2; b=3", "b").empty());
	CHECK(cookieNamed("ab=1", "b").empty());
	CHECK(cookieNamed("", "b").empty());
}

TEST_CASE("web request: a form's field is decoded, or isn't one") {
	CHECK(formField("token=a%2Bb+c&x=1", "token") == "a+b c");
	CHECK(formField("x=1", "token") == std::nullopt);
	CHECK(formField("token=%zz", "token") == std::nullopt);
	CHECK(formField("token=%2", "token") == std::nullopt);
}

TEST_CASE("web request: the language is the first the browser likes that there is") {
	const std::vector<std::string> offered{"en", "es", "fr", "pt-BR"};
	CHECK(languageFor("fr-CA,fr;q=0.9,en;q=0.8", offered) == "fr");
	CHECK(languageFor("en;q=0.1, es;q=0.8", offered) == "es");
	CHECK(languageFor("pt-br", offered) == "pt-BR");
	CHECK(languageFor("de", offered) == "en");
	CHECK(languageFor("", offered) == "en");
	CHECK(languageFor("*", offered) == "en");
	CHECK(languageFor("fr", {}).empty());
}

TEST_CASE("web request: every answer says what a browser must not do with it") {
	const std::string head = answerHead(plainAnswer(404), true);
	CHECK(head.starts_with("HTTP/1.1 404 "));
	for(const std::string_view header :
	    {"X-Content-Type-Options: nosniff", "Referrer-Policy: no-referrer", "X-Frame-Options: DENY",
	     "Content-Security-Policy: default-src 'none'", "Cache-Control: no-store"})
		CHECK_MESSAGE(head.contains(header), header);
	CHECK(head.ends_with("\r\n\r\n"));
}

TEST_CASE("page message: what a page's script says is read within bounds") {
	const auto hello =
	    readPageMessage(R"(h{"session":"abc","language":"fr","got":3,"early":2,"width":390,"height":844,)"
		                R"("scale":3,"dark":true,"touch":true,"contrast":false})");
	REQUIRE(hello);
	CHECK(hello->kind == PageMessage::Kind::Hello);
	CHECK(hello->hello.session == "abc");
	CHECK(hello->hello.language == "fr");
	CHECK(hello->hello.got == 3);
	CHECK(hello->hello.early == 2);
	CHECK(hello->hello.display == Display{.width = 390, .height = 844, .scale = 3.0f, .dark = true, .touch = true});

	const auto wild = readPageMessage(R"(d{"width":1e9,"height":-5,"scale":1e300,"dark":"yes"})");
	REQUIRE(wild);
	CHECK(wild->hello.display == bounded(wild->hello.display));
	CHECK(wild->hello.display.height == 200);
	CHECK_FALSE(wild->hello.display.dark);

	const auto input = readPageMessage(R"(i12 {"kind":"press","id":7,"x":3.5,"y":8})");
	REQUIRE(input);
	CHECK(input->number == 12);
	CHECK(input->input.kind == affresco::html::Input::Kind::Press);
	CHECK(input->input.id == 7);
	CHECK(readPageMessage("g41")->number == 41);
	CHECK(readPageMessage("l")->kind == PageMessage::Kind::Lost);

	for(const std::string_view broken :
	    {"", "x", "h", "h[]", "hnull", "i", "i1", "i1 ", "i-1 {}", "i1 {}", "i1 {\"kind\":\"accept\"}", "g", "g-1",
	     "g1x", "g99999999999999999999999", "l1", "d{\"width\":"})
		CHECK_MESSAGE(!readPageMessage(broken), broken);
	CHECK_FALSE(readPageMessage("h{\"session\":\"" + std::string(100, 'a') + "\"}"));
	CHECK_FALSE(readPageMessage("d{\"x\":\"" + std::string(5000, 'a') + "\"}"));
}

TEST_CASE("web files: a file is there while someone holds it, and gzip gives back what it was given") {
	std::string text;
	for(int i = 0; i < 2000; ++i) text += "line " + std::to_string(i % 17) + "\n";
	const std::string packed = gzip(text);
	REQUIRE(packed.size() > 18);
	CHECK(packed.size() < text.size() / 4);
	CHECK(packed.starts_with("\x1f\x8b\x08"));
	// The same data as a zlib stream, which the imaging module reads
	std::vector<std::uint8_t> stream{0x78, 0x5e};
	stream.insert(stream.end(), packed.begin() + 10, packed.end() - 8);
	std::uint32_t low = 1, high = 0;
	for(const char c : text) {
		low = (low + static_cast<unsigned char>(c)) % 65521U;
		high = (high + low) % 65521U;
	}
	for(const std::uint32_t part : {high >> 8U, high, low >> 8U, low})
		stream.push_back(static_cast<std::uint8_t>(part));
	const auto back = affresco::imaging::stb::inflate(stream, text.size());
	REQUIRE(back);
	CHECK(std::string(back->begin(), back->end()) == text);

	FileShelf shelf;
	int made = 0;
	auto held = shelf.put("text/plain", [&made, &text] {
		++made;
		return text;
	});
	const std::string name = held->name();
	CHECK(name.size() == 32);
	CHECK(made == 0); // nobody asked for it yet
	REQUIRE(shelf.find(name));
	CHECK(*shelf.find(name)->file().bytes == text);
	CHECK(*shelf.find(name)->file().smaller == packed);
	CHECK(made == 1);
	CHECK(shelf.size() == 1);
	held.reset();
	CHECK_FALSE(shelf.find(name));
	CHECK(shelf.size() == 0);
}

// NOLINTEND(bugprone-unchecked-optional-access)
