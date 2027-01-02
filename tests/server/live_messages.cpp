/// @file
/// The live binding's messages, read and written with no socket.

#include <affresco/live/Messages.hpp>

#include <doctest/doctest.h>

#include <string>
#include <variant>

namespace affresco::live {
namespace {

/// The refusal a message is answered with. @param text The message. @return It, as the wire says it.
json refusalOf(const std::string& text) {
	const Incoming read = readMessage(text);
	const auto* fault = std::get_if<Fault>(&read);
	REQUIRE_MESSAGE(fault, text);
	return json::parse(refusedText(fault->id, fault->refusal));
}

} // namespace

TEST_CASE("live: a hello says who and how, and what a later version adds is passed over") {
	const Incoming read = readMessage(
	    R"({"type":"hello","protocol":1,"client":"guest","contract":"9f2c41d0","device":"phone","locale":"it","code":"abc","new":1})");
	const auto* hello = std::get_if<Hello>(&read);
	REQUIRE(hello);
	CHECK(hello->protocol == 1);
	CHECK(hello->client == "guest");
	CHECK(hello->contract == "9f2c41d0");
	CHECK(hello->code == "abc");
	CHECK(refusalOf(R"({"type":"hello"})")["at"] == "protocol");
	CHECK(refusalOf(R"({"type":"hello","protocol":1,"code":"a","token":"b"})")["kind"] == "shape");
	CHECK(refusalOf(R"({"type":"hello","protocol":1,"code":7})")["at"] == "code");
}

TEST_CASE("live: a call is read with everything it names, and nothing it doesn't") {
	const Incoming read = readMessage(
	    R"({"type":"watch","id":2,"query":"tableOrder","pull":["state",{"lines":["count"]}],"since":4819})");
	const auto* call = std::get_if<Call>(&read);
	REQUIRE(call);
	CHECK(call->id == 2);
	CHECK(call->request.verb == server::Verb::Watch);
	CHECK(call->request.name == "tableOrder");
	CHECK(call->request.since == 4819);
	CHECK(call->request.pull == json::parse(R"(["state",{"lines":["count"]}])"));
	CHECK(refusalOf(R"({"type":"run","id":4,"command":"placeOrder"})")["at"] == "key");
	CHECK(refusalOf(R"({"type":"run","id":4,"command":"placeOrder","key":"k","viewer":"owner"})")["at"] == "viewer");
	CHECK(refusalOf(R"({"type":"read","id":4})")["id"] == 4);
	CHECK(refusalOf(R"({"type":"watch","id":4,"query":"a","topic":"b"})")["at"] == "topic");
	CHECK(refusalOf(R"({"type":"read","query":"menu"})")["at"] == "id");
	CHECK(refusalOf(R"({"type":"read","id":-1,"query":"menu"})")["at"] == "id");
	CHECK(refusalOf(R"({"type":"eval","id":1})")["at"] == "type");
	CHECK(refusalOf("[1]")["kind"] == "shape");
	CHECK(refusalOf("{")["kind"] == "shape");
	CHECK(refusalOf(R"({"type":"read","id":1,"query":")" + std::string(maxTextBytes + 1, 'a') + "\"}")["at"] ==
	      "query");
}

TEST_CASE("live: a trace is a label, kept only when it is one") {
	const std::string place = "00-7c1e4a52d0f84b6e9a3310c5e2b7f4a1-00f067aa0ba902b7-01";
	const Incoming good = readMessage(R"({"type":"read","id":1,"query":"menu","trace":")" + place + "\"}");
	CHECK(std::get<Call>(good).request.trace == place);
	const Incoming bad = readMessage(R"({"type":"read","id":1,"query":"menu","trace":"anything"})");
	CHECK(std::get<Call>(bad).request.trace.empty());
}

TEST_CASE("live: a verb a package adds is handed over whole") {
	const Incoming read = readMessage(R"({"type":"ask","id":7,"words":"Can we split the bill?","picks":["#total"]})");
	const auto* other = std::get_if<Other>(&read);
	REQUIRE(other);
	CHECK(other->verb == "ask");
	CHECK(other->message == json::parse(R"({"words":"Can we split the bill?","picks":["#total"]})"));
	const Incoming contract = readMessage(R"({"type":"contract","id":8,"role":"guest"})");
	REQUIRE(std::holds_alternative<Other>(contract));
	CHECK(std::get<Other>(contract).verb == "contract");
	CHECK(refusalOf(R"({"type":"contract","role":"guest"})")["at"] == "id");
}

TEST_CASE("live: what the server says is written as section 5 of the RFC shows it") {
	server::Viewer viewer;
	viewer.id = "table-7";
	viewer.roles = {"guest"};
	viewer.names = {{"table", 7}};
	CHECK(
	    welcomeText({.viewer = &viewer, .contract = "9f2c41d0", .version = 4812}) ==
	    R"({"type":"welcome","viewer":{"id":"table-7","roles":["guest"],"table":7},"contract":"9f2c41d0","version":4812})");
	server::Result result;
	result.version = 4812;
	CHECK(answerText(2, server::Verb::Watch, result) == R"({"type":"result","id":2,"version":4812,"value":null})");
	result.version = 4813;
	result.value = {{"state", "open"}};
	result.undo = "u_91";
	CHECK(answerText(4, server::Verb::Run, result) ==
	      R"({"type":"done","id":4,"version":4813,"value":{"state":"open"},"undo":"u_91"})");
	const json patch = json::parse(R"([{"op":"replace","path":"/lines/0/state","value":"ready"}])");
	CHECK(
	    changeText(2, sharedText(4819, "patch", patch)) ==
	    R"({"type":"change","id":2,"version":4819,"patch":[{"op":"replace","path":"/lines/0/state","value":"ready"}]})");
	CHECK(eventText(3, "lineReady", sharedText(4819, "value", {{"table", 7}})) ==
	      R"({"type":"event","id":3,"topic":"lineReady","version":4819,"value":{"table":7}})");
	CHECK(refusedText(
	          5, {.kind = server::RefusalKind::Missing, .message = "There is no such record for you.", .at = "node"}) ==
	      R"({"type":"refused","id":5,"kind":"missing","message":"There is no such record for you.","at":"node"})");
	result = {};
	result.version = 4831;
	result.again = true;
	CHECK(watchText(2, result) == R"({"type":"change","id":2,"version":4831,"patch":[]})");
}

} // namespace affresco::live
