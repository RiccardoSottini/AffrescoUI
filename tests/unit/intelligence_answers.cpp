/// @file
/// @brief A provider's answer is untrusted input (modules/intelligence, Providers.cpp): any server, a local one
/// included, may send fields of any type. A valid answer of an odd shape is read (arguments as an object, a numeric
/// id, a null stop reason), a field of the wrong type reads as "" or {}, the token counts are bounded so the limit on
/// what a request spends always holds, and the agent sends the host only a revision's edits, whatever the model
/// adds. A fake network; no real server.

#include "AgentHarness.hpp"

#include <affresco/intelligence/Providers.hpp>

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <atomic>
#include <set>
#include <string>
#include <variant>

using affresco::json;
namespace intelligence = affresco::intelligence;
namespace network = affresco::network;
using agentharness::Harness;
using agentharness::toolUse;

namespace {

/// @brief The most tokens an answer's count is read as (Providers.cpp's bound).
constexpr long long maxReported = 1LL << 40;

/// @brief A Messages API answer reporting a count of tokens written.
/// @param count The count, as JSON text (any value).
/// @return The tokens it is read as.
long long anthropicCount(const std::string& count) {
	return intelligence::parseTurn(intelligence::Kind::Anthropic,
	                               R"({"content": [], "stop_reason": "end_turn", "usage": {"output_tokens": )" + count +
	                                   "}}")
	    .outputTokens;
}

/// @brief A Chat Completions answer reporting a count of tokens written.
/// @param count The count, as JSON text (any value).
/// @return The tokens it is read as.
long long openaiCount(const std::string& count) {
	return intelligence::parseTurn(intelligence::Kind::OpenAICompatible,
	                               R"({"choices": [{"message": {"content": "hi"}, "finish_reason": "stop"}],
	                                   "usage": {"completion_tokens": )" +
	                                   count + "}}")
	    .outputTokens;
}

/// @brief A Chat Completions answer that calls one tool.
/// @param name The tool.
/// @param arguments Its arguments, as the server sends them (a JSON text, or an object).
/// @param tokens The tokens it reports.
/// @return The body.
std::string toolCall(const std::string& name, const json& arguments, const json& tokens = 10) {
	return json{
	    {"choices",
		 {{{"message",
		    {{"role", "assistant"},
		     {"content", ""},
		     {"tool_calls",
		      {{{"id", "c"}, {"type", "function"}, {"function", {{"name", name}, {"arguments", arguments}}}}}}}},
		   {"finish_reason", "tool_calls"}}}},
	    {"usage", {{"completion_tokens", tokens}}}}
	    .dump();
}

} // namespace

TEST_CASE("intelligence answers: a Messages API answer of an odd shape is read, its odd fields as \"\" or {}") {
	const intelligence::Turn turn = intelligence::parseTurn(intelligence::Kind::Anthropic, R"({
		"content": [5, "text", null, [], {"type": 7}, {"type": "text", "text": 3}, {"type": "text", "text": "Hi."},
		            {"type": "tool_use", "id": 12, "name": "get_screen", "input": "not an object"},
		            {"type": "tool_use", "id": "toolu_2", "name": ["x"], "input": {"outline": true}}],
		"stop_reason": null, "usage": "many"})");
	CHECK(turn.text == "Hi."); // the text block with a number for its text reads as "", and adds nothing
	REQUIRE(turn.calls.size() == 2);
	CHECK(turn.calls[0].id.empty());
	CHECK(turn.calls[0].name == "get_screen");
	CHECK(turn.calls[0].input == json::object());
	CHECK(turn.calls[1].id == "toolu_2");
	CHECK(turn.calls[1].name.empty()); // refused later as a tool of no name
	CHECK(turn.calls[1].input["outline"] == true);
	CHECK(turn.stop.empty());
	CHECK(turn.outputTokens == 0);
	CHECK(turn.message["content"].size() == 9); // kept whole, as the provider sent it

	CHECK_THROWS_AS((void)intelligence::parseTurn(intelligence::Kind::Anthropic, R"({"content": {"type": "text"}})"),
	                std::runtime_error);
	CHECK_THROWS_AS((void)intelligence::parseTurn(intelligence::Kind::Anthropic, R"([1, 2])"), std::runtime_error);
	CHECK(intelligence::parseTurn(intelligence::Kind::Anthropic, R"({"content": [], "stop_reason": 4})").stop.empty());
}

TEST_CASE("intelligence answers: a Chat Completions answer with arguments as an object, odd ids and odd calls") {
	const intelligence::Turn turn = intelligence::parseTurn(intelligence::Kind::OpenAICompatible, R"({
		"choices": [{"message": {"content": "Looking.", "tool_calls": [
			{"id": 4, "type": "function", "function": {"name": "get_screen", "arguments": {"outline": true}}},
			"not a call", null, 7,
			{"id": "b", "function": {"name": 9, "arguments": "{\"at\": \"#title\"}"}},
			{"id": "c", "function": "get_screen"},
			{"id": "d", "function": {"name": "find_nodes", "arguments": null}},
			{"id": "e", "function": {"name": "find_nodes", "arguments": "[1]"}}]},
			"finish_reason": null}]})");
	CHECK(turn.text == "Looking.");
	REQUIRE(turn.calls.size() == 5); // the calls that aren't objects skipped
	CHECK(turn.calls[0].id.empty());
	CHECK(turn.calls[0].name == "get_screen");
	CHECK(turn.calls[0].input["outline"] == true); // the object itself, as some compatible servers send it
	CHECK(turn.calls[1].id == "b");
	CHECK(turn.calls[1].name.empty());
	CHECK(turn.calls[1].input["at"] == "#title");
	CHECK(turn.calls[2].name.empty());
	CHECK(turn.calls[2].input == json::object());
	CHECK(turn.calls[3].input == json::object());
	CHECK(turn.calls[4].input == json::object());
	CHECK(turn.stop == "tools");
	CHECK(turn.message["tool_calls"].size() == 8); // kept whole

	const intelligence::Turn plain = intelligence::parseTurn(
	    intelligence::Kind::OpenAI, R"({"choices": [{"message": {"content": 5}, "finish_reason": 3}], "usage": 1})");
	CHECK(plain.text.empty());
	CHECK(plain.calls.empty());
	CHECK(plain.stop.empty());
	CHECK(plain.message == json{{"role", "assistant"}, {"content", ""}});
	CHECK(intelligence::parseTurn(intelligence::Kind::OpenAI, R"({"choices": [{"message": "x"}]})").text.empty());
	CHECK_THROWS_AS((void)intelligence::parseTurn(intelligence::Kind::OpenAI, R"({"choices": [5]})"),
	                std::runtime_error);
	CHECK_THROWS_AS((void)intelligence::parseTurn(intelligence::Kind::OpenAI, R"({"choices": {}})"),
	                std::runtime_error);
}

TEST_CASE("intelligence answers: a token count is an integer in [0, 2^40], anything else 0") {
	for(const auto& count : {anthropicCount, openaiCount}) {
		CHECK(count("42") == 42);
		CHECK(count("0") == 0);
		CHECK(count("1099511627776") == maxReported);
		CHECK(count("4611686018427387904") == maxReported);  // 2^62
		CHECK(count("18446744073709551615") == maxReported); // 2^64 - 1, not -1
		CHECK(count("-5") == 0);
		CHECK(count("-9000000000000000000") == 0);
		CHECK(count("1e300") == maxReported); // no out-of-range conversion
		CHECK(count("-1e300") == 0);
		CHECK(count("42.9") == 42); // a number written as a float, truncated as before
		CHECK(count("\"12\"") == 0);
		CHECK(count("null") == 0);
		CHECK(count("[1]") == 0);
		CHECK(count("{\"a\": 1}") == 0);
	}
}

TEST_CASE("intelligence answers: a compatible server sending a tool's arguments as an object completes the request") {
	std::atomic<int> answered = 0;
	Harness harness("openai-compatible", "llama3.2");
	harness.server->answer = [&answered](const network::Request&) -> std::variant<std::string, network::Failure> {
		if(answered++ == 0)
			return toolCall("submit_revision", json{{"message", "Q4"}, {"set", {{"/state/board", "Q4"}}}});
		return toolCall("reply", json{{"text", "Proposed the board Q4."}});
	};
	const json reply = harness.ask("Show Q4");
	CHECK(reply.value("text", "") == "Proposed the board Q4.");
	REQUIRE(harness.revisions.size() == 1);
	CHECK(harness.revisions[0]["set"]["/state/board"] == "Q4");
	CHECK(harness.requests().size() == 2);
}

TEST_CASE("intelligence answers: a server reporting a negative or huge count still stops at the request's tokens") {
	SUBCASE("a negative count first doesn't lower the sum") {
		std::atomic<int> answered = 0;
		Harness harness("openai-compatible", "llama3.2");
		harness.server->answer = [&answered](const network::Request&) -> std::variant<std::string, network::Failure> {
			const json tokens = answered++ == 0 ? json(-9000000000000000000LL) : json(25000);
			return toolCall("get_screen", json{{"outline", true}}, tokens);
		};
		const json reply = harness.ask("Look around");
		CHECK(reply.value("error", "").find("whole budget of tokens") != std::string::npos);
		CHECK(harness.requests().size() == 4); // 0, 25,000, 50,000, then 75,000 is over 60,000
	}
	SUBCASE("a huge unsigned count isn't read as -1") {
		Harness harness("openai-compatible", "llama3.2");
		harness.server->answer = [](const network::Request&) -> std::variant<std::string, network::Failure> {
			return toolCall("get_screen", json{{"outline", true}}, json(18446744073709551615ULL));
		};
		const json reply = harness.ask("Look around");
		CHECK(reply.value("error", "").find("whole budget of tokens") != std::string::npos);
		CHECK(harness.requests().size() == 1);
	}
	SUBCASE("a float out of any integer's range is the bound") {
		Harness harness("anthropic", "claude-haiku-5-5");
		harness.keys->write("intelligence/anthropic", "sk-ant-test-key");
		harness.server->answer = [](const network::Request&) -> std::variant<std::string, network::Failure> {
			json body = json::parse(toolUse("t", "get_screen", {{"outline", true}}));
			body["usage"]["output_tokens"] = 1e300;
			return body.dump();
		};
		const json reply = harness.ask("Look around");
		CHECK(reply.value("error", "").find("whole budget of tokens") != std::string::npos);
		CHECK(harness.requests().size() == 1);
	}
}

TEST_CASE("intelligence answers: a revision the model writes reaches the host with its edits only") {
	const std::set<std::string> sent{"type", "author", "message", "set", "add", "remove",
	                                 "move", "patch",  "assets",  "run", "id"};
	const json extra = {{"accept", true},   {"mode", "apply"}, {"author", "person"},
	                    {"grant", {"all"}}, {"proposal", 99},  {"type", "commit"}};
	const auto checkRevision = [&sent](const json& revision, const std::string& author) {
		for(const auto& [key, value] : revision.items()) CHECK_MESSAGE(sent.contains(key), key);
		CHECK(revision["type"] == "revision");
		CHECK(revision["author"] == author);
		CHECK(revision["set"]["/state/board"] == "Q4");
	};
	SUBCASE("without tools") {
		Harness harness("claude-code", "haiku");
		json revision = {{"message", "m"}, {"set", {{"/state/board", "Q4"}}}};
		revision.update(extra);
		harness.claudeAnswers = {json{{"reply", "Done."}, {"revision", revision}, {"accept", true}}.dump()};
		CHECK(harness.ask("Show Q4").value("text", "") == "Done.");
		REQUIRE(harness.revisions.size() == 1);
		checkRevision(harness.revisions[0], "claude-code");
	}
	SUBCASE("with tools") {
		std::atomic<int> answered = 0;
		Harness harness("anthropic", "claude-haiku-5-5");
		harness.keys->write("intelligence/anthropic", "sk-ant-test-key");
		harness.server->answer = [&](const network::Request&) -> std::variant<std::string, network::Failure> {
			if(answered++ > 0) return toolUse("r", "reply", {{"text", "Proposed."}});
			json input = {{"message", "m"}, {"set", {{"/state/board", "Q4"}}}};
			input.update(extra);
			return toolUse("t", "submit_revision", input);
		};
		CHECK(harness.ask("Show Q4").value("text", "") == "Proposed.");
		REQUIRE(harness.revisions.size() == 1);
		checkRevision(harness.revisions[0], "anthropic");
	}
}
