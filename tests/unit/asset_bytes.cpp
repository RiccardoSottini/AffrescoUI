/// @file
/// @brief What assetBytesProblem() accepts as an asset's bytes, and where text that is UTF-8 by its shape only
/// (overlong forms, surrogates, code points past U+10FFFF) goes: kept and handed back as bytes, refused by the types
/// that parse it, with the reason reported, never thrown as another error.

#include "Helpers.hpp"
#include "HistoryFiles.hpp"

#include <affresco/core/Assets.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

using affresco::assetBytesProblem;
using affresco::json;

namespace {

/// @brief Bytes shaped as UTF-8 that no decoder gives: an overlong form (E0 80 80), a surrogate (ED A0 80), and
/// U+110000 (F4 90 80 80).
constexpr std::string_view shapedOnly = "a\xE0\x80\x80"
                                        "b\xED\xA0\x80"
                                        "c\xF4\x90\x80\x80"
                                        "d";

/// @brief A revision bringing an asset given as base64.
/// @param name Its name.
/// @param type Its type.
/// @param bytes Its bytes.
/// @return The revision.
json bringing(const std::string& name, const std::string& type, const std::string& bytes) {
	return {{"author", "app"},
	        {"message", "m"},
	        {"assets", json::array({{{"name", name}, {"type", type}, {"data", affresco::encodeBase64(bytes)}}})}};
}

} // namespace

TEST_CASE("asset bytes: text is checked by its shape: what it accepts and refuses") {
	for(const char* type :
	    {"text/plain", "image/svg+xml", "application/json", "application/vnd.affrescoui.sound+json"}) {
		CAPTURE(type);
		CHECK_FALSE(assetBytesProblem(type, "plain ascii"));
		CHECK_FALSE(assetBytesProblem(type, "caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x8E\xA8")); // 2, 3 and 4 bytes
		CHECK_FALSE(assetBytesProblem(type, shapedOnly));                                  // by its shape: recorded
		const std::string why = std::string_view(type).starts_with("image/") ? " (they don't start as such a file does)"
		                                                                     : " (expected UTF-8 text)";
		const std::string expected = "its bytes aren't " + std::string(type) + why;
		CHECK(assetBytesProblem(type, std::string("a\0b", 3)) == expected);
		CHECK(assetBytesProblem(type, "\xC0\x80") == expected);         // C0 and C1 never start a sequence
		CHECK(assetBytesProblem(type, "\xF5\x80\x80\x80") == expected); // past F4
		CHECK(assetBytesProblem(type, "\x80") == expected);             // a continuation alone
		CHECK(assetBytesProblem(type, "\xE2\x82") == expected);         // cut short
		CHECK(assetBytesProblem(type, "\xE2(\xAC") == expected);        // not a continuation
	}
}

TEST_CASE("asset bytes: text UTF-8 by its shape only is kept as bytes, through a history, never turned into JSON") {
	const affresco::test::TemporaryFolder folder;
	const affresco::format::Rules rules;
	const std::filesystem::path history = folder.path() / "a.history";
	{
		affresco::vcs::Repository repository(rules, affresco::test::permissionsScreen());
		static_cast<void>(repository.openHistory(history));
		const std::optional<std::string> error =
		    repository.commit(bringing("notes.txt", "text/plain", std::string(shapedOnly)));
		INFO(error.value_or(""));
		REQUIRE_FALSE(error);
		REQUIRE(repository.assetBytes("notes.txt"));
		CHECK(*repository.assetBytes("notes.txt") == shapedOnly);
		CHECK_NOTHROW(static_cast<void>(repository.versionParts().dump())); // names and hashes, not the bytes
	}
	affresco::vcs::Repository reloaded(rules, affresco::test::permissionsScreen());
	REQUIRE(reloaded.openHistory(history).loaded);
	REQUIRE(reloaded.assetBytes("notes.txt"));
	CHECK(*reloaded.assetBytes("notes.txt") == shapedOnly);
}

TEST_CASE("asset bytes: types that parse their text refuse it with their reason") {
	const affresco::format::Rules rules;
	affresco::vcs::Repository repository(rules, affresco::test::permissionsScreen());
	const std::string text = R"({"a": ")" + std::string(shapedOnly) + R"("})";
	std::optional<std::string> error;
	CHECK_NOTHROW(error = repository.commit(bringing("data.json", "application/json", text)));
	REQUIRE(error);
	CHECK(error.value_or("").contains("asset 'data.json': isn't JSON"));
	CHECK_NOTHROW(error =
	                  repository.commit(bringing("tune.sound.json", "application/vnd.affrescoui.sound+json", text)));
	REQUIRE(error);
	CHECK(error.value_or("").contains("asset 'tune.sound.json'"));
	CHECK(repository.assets().empty());
}
