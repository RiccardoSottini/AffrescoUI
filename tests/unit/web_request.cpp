/// @file
/// Unit tests of what an app's pages read from strangers (modules/ui/pages): what a browser says of itself, the
/// languages it asks for, and the messages of a page's script; and of the files they make. Requests themselves are the
/// listener's (tests/server/http_reader.cpp).

#include "io/Stb.hpp"

#include <affresco/pages/PageMessage.hpp>
#include <affresco/pages/PageRequest.hpp>
#include <affresco/pages/WebFiles.hpp>

#include <doctest/doctest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// throws, failing the test

using namespace affresco::pages;

TEST_CASE("web request: what a browser says of itself") {
	PageRequest request;
	request.read("accept-language", "fr-CA,fr;q=0.9,en;q=0.8");
	request.read("accept-encoding", "gzip, Deflate;q=0.5, br;q=0, zstd");
	request.read("user-agent", "Mozilla Mobile");
	request.read("sec-fetch-site", "Cross-Site");
	CHECK_FALSE(request.mobile);
	request.read("sec-ch-ua-mobile", "?1");
	request.read("x-other", "nothing reads it");
	CHECK(request.languages == "fr-CA,fr;q=0.9,en;q=0.8");
	CHECK(request.encodings == std::vector<std::string>{"gzip", "deflate", "zstd"});
	CHECK(request.agent == "Mozilla Mobile");
	CHECK(request.site == "cross-site");
	CHECK(request.mobile == true);
	CHECK(cookieName("localhost:7420", false) == "affresco-7420");
	CHECK(cookieName("localhost", false) == "affresco-80");
	CHECK(cookieName("app.example.com", true) == "__Host-affresco");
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
	    {"", "x", "h", "h[]", "hnull", "i", "i1", "i1 ", "i-1 {}", "i1 {}", R"(i1 {"kind":"accept"})", "g", "g-1",
	     "g1x", "g99999999999999999999999", "l1", R"(d{"width":)"})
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
