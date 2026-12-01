/// @file
/// @brief A message written once for many peers (Session::lineOf() and sendText()) reaches each with the bytes
/// Session::send() gives it: one line of JSON, with bytes that aren't UTF-8 written as U+FFFD.

#include "Helpers.hpp"

#include <affresco/channel/Session.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <string>
#include <string_view>
#include <vector>

using affresco::json;

namespace {

/// @brief A peer's end of a channel that keeps every line as it was sent, byte for byte.
class RawChannel final : public affresco::Channel {
public:
	/// @brief Keeps a line. @param message It.
	void send(std::string_view message) override { lines.emplace_back(message); }

	std::vector<std::string> lines; ///< Every line sent, oldest first.
};

/// @brief The messages compared: plain, nested, non-ASCII, and with bytes that aren't UTF-8.
/// @return The messages.
std::vector<json> messages() {
	return {
	    json{{"type", "event"}, {"name", "saved"}, {"value", {{"count", 3}, {"list", {1, 2.5, nullptr, true}}}}},
	    json{{"type", "error"}, {"message", "caf\xC3\xA9 \xE2\x9C\x93 line\nbreak \"quoted\""}, {"revision", 4}},
	    json{{"type", "error"}, {"message", std::string("cut \xC3 and \xFF\xFE here")}, {"revision", 5}},
	};
}

} // namespace

TEST_CASE("session line: sendText(lineOf()) sends what send() sends, byte for byte") {
	const affresco::format::Rules rules;
	affresco::vcs::Repository versions{rules, affresco::test::permissionsScreen()};
	RawChannel direct, written;
	affresco::channel::Session first(direct, versions, "first");
	affresco::channel::Session second(written, versions, "second");
	for(const json& message : messages()) {
		direct.lines.clear();
		written.lines.clear();
		first.send(message);
		second.sendText(affresco::channel::Session::lineOf(message));
		REQUIRE(direct.lines.size() == 1u);
		REQUIRE(written.lines.size() == 1u);
		CHECK(direct.lines[0] == written.lines[0]);
		CHECK(written.lines[0] == message.dump(-1, ' ', false, json::error_handler_t::replace)); // as send() wrote it
		CHECK(written.lines[0].find('\n') == std::string::npos);                                 // one line
	}
}

TEST_CASE("session line: bytes that aren't UTF-8 are written as U+FFFD, the rest unchanged") {
	const std::string line = affresco::channel::Session::lineOf(messages()[2]);
	CHECK(line.find("cut \xEF\xBF\xBD and \xEF\xBF\xBD\xEF\xBF\xBD here") != std::string::npos);
	CHECK(json::parse(line)["revision"] == 5);
}
