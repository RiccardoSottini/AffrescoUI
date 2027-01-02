/// @file
/// The doors out of a server (server/Connections.hpp, server/Exchanges.hpp): how a call is built, what it can't hold,
/// how an answer is read, and which addresses are out of reach. No call leaves this computer.

#include <affresco/net/PrivateAddress.hpp>
#include <affresco/server/Exchanges.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

using namespace affresco;
using namespace affresco::server;

namespace {

/// A server with one connection. @param operations Its operations. @param more More of its keys. @return It.
std::shared_ptr<const Program> shop(const std::string& operations, const std::string& more = "") {
	json program;
	program["index.server.lisp"]["shop"] = "(defserver shop \"A shop.\")";
	program["index.server.lisp"]["key"] = "(defsecret key \"The provider's key.\")";
	program["index.server.lisp"]["bank"] =
	    R"((defconnection bank "A bank." :url "https://bank.example.com/v1/" )" + more + operations + ")";
	const json document = {{"format", serverFormat}, {"version", 1}, {"program", {{"", program}}}};
	return std::make_shared<const Program>(document);
}

/// Connections that send nothing. @param reply What answers. @return They.
Connections still(const Reply& reply = {.status = 200, .body = {}}) {
	ConnectionOptions options;
	options.secret = [](const std::string& name) {
		return name == "key" ? std::optional<std::string>("sesame") : std::nullopt;
	};
	return {options, [reply = reply](const OutgoingCall&) { return reply; }};
}

/// Why a call can't be built. @param program The server. @param with What it is given. @return Why, or "".
std::string refusal(const std::shared_ptr<const Program>& program, const json& with = json::object()) {
	try {
		(void)still().build(*program, "bank.go", with);
	} catch(const CallFailed& error) {
		CHECK_FALSE(error.again());
		CHECK(std::string(error.what()).find("sesame") == std::string::npos);
		return error.what();
	}
	return "";
}

/// A header of a call. @param call It. @param name The header. @return Its value, or "".
std::string header(const OutgoingCall& call, const std::string& name) {
	const auto found = std::ranges::find(call.headers, name, &std::pair<std::string, std::string>::first);
	return found == call.headers.end() ? "" : found->second;
}

} // namespace

TEST_CASE("a call is built from the program's own words") {
	const auto program = shop("(operation go \"Pays.\" :post \"/pay/{to}/now\" :query {:day day :note note} "
	                          ":headers {\"Idempotency-Key\" key} :body {:amount amount :currency \"EUR\" :note note})",
	                          ":auth {:secret key} :timeout 2500 :trace true ");
	const OutgoingCall call = still().build(
	    *program, "bank.go", {{"to", "../a b"}, {"day", "1&2"}, {"key", "k1"}, {"amount", 5}}, "00-trace");
	CHECK(call.method == "POST");
	CHECK(call.url == "https://bank.example.com/v1/pay/..%2Fa%20b/now?day=1%262");
	CHECK(header(call, "Idempotency-Key") == "k1");
	CHECK(header(call, "Authorization") == "Bearer sesame");
	CHECK(header(call, "traceparent") == "00-trace");
	CHECK(json::parse(call.body) == json{{"amount", 5}, {"currency", "EUR"}});
	CHECK(call.timeoutMs == 2500);

	ConnectionOptions elsewhere;
	elsewhere.urls["bank"] = "http://127.0.0.1:8080";
	elsewhere.privateHosts = {"127.0.0.1"};
	const auto plain = shop(R"((operation go "Asks." :get "/x"))");
	const OutgoingCall sandbox = Connections(elsewhere, nullptr).build(*plain, "bank.go", json::object());
	CHECK(sandbox.url == "http://127.0.0.1:8080/x");
	CHECK(sandbox.body.empty());
	CHECK(sandbox.headers.empty()); // no trace leaves unless the connection says so
	int status = 0;
	CHECK_THROWS_AS((void)Connections(elsewhere, nullptr).call(*plain, "bank.go", {}, "", status), CallFailed);
}

TEST_CASE("what a call can't hold is refused, and no secret is in the words") {
	const auto keyed = shop(R"((operation go "Pays." :post "/pay/{to}" :headers {"X-Note" note}))");
	CHECK(refusal(keyed).find("\"to\" in its path takes a text or a number") != std::string::npos);
	CHECK(refusal(keyed, {{"to", ""}}).find("is empty") != std::string::npos);
	CHECK(refusal(keyed, {{"to", ".."}}).find("would lead elsewhere") != std::string::npos);
	CHECK(refusal(keyed, {{"to", "a"}, {"note", "a\r\nHost: b"}}).find("a header holds") != std::string::npos);
	CHECK(refusal(keyed, {{"to", "a"}, {"note", {{"a", 1}}}}).find("X-Note") != std::string::npos);
	CHECK(refusal(keyed, {{"to", "a"}}).empty());
	for(const char* name : {"Authorization", "cookie", "HOST", "traceparent", "Content-Length"})
		CHECK(refusal(shop("(operation go \"Pays.\" :post \"/\" :headers {\"" + std::string(name) + "\" note})"),
		              {{"note", "a"}})
		          .find("is the engine's") != std::string::npos);
	CHECK(refusal(shop("(operation go \"Pays.\" :post \"/\")", ":auth {:secret other} ")).find("\"other\"") !=
	      std::string::npos);
}

TEST_CASE("an answer is read within its bounds") {
	const auto program = shop(R"((operation go "Asks." :get "/"))");
	const auto answered = [&](const Reply& reply) {
		int status = 0;
		return still(reply).call(*program, "bank.go", json::object(), "", status);
	};
	CHECK(answered({.status = 200, .body = R"({"id":1})"}) == json{{"id", 1}});
	CHECK(answered({.status = 204}).is_null());
	CHECK(answered({.status = 200, .body = "plain \xff text"}).is_string());
	const auto fails = [&](const Reply& reply, bool again) {
		try {
			(void)answered(reply);
		} catch(const CallFailed& error) {
			CHECK(error.again() == again);
			CHECK(error.status() == reply.status);
			CHECK(std::string(error.what()).find("sesame") == std::string::npos);
			return true;
		}
		return false;
	};
	CHECK(fails({.status = 503, .body = "sesame"}, true));
	CHECK(fails({.status = 429}, true));
	CHECK(fails({.status = 404}, false));
	CHECK(fails({.status = 302}, false));
	CHECK(fails({.status = 200, .body = std::string(Connections::maxAnswerBytes + 1, 'a')}, false));
	CHECK(fails({.status = 200, .body = std::string(100, '[') + std::string(100, ']')}, false));
}

TEST_CASE("private addresses are known, however they are written") {
	for(const char* host : {"localhost",
	                        "a.localhost",
	                        "printer.local",
	                        "printer",
	                        "127.0.0.1",
	                        "127.1",
	                        "2130706433",
	                        "0x7f000001",
	                        "a.0x7f",
	                        "10.1.2.3",
	                        "172.16.0.1",
	                        "172.31.255.255",
	                        "192.168.1.1",
	                        "169.254.169.254",
	                        "100.64.0.1",
	                        "0.0.0.0",
	                        "224.0.0.1",
	                        "255.255.255.255",
	                        "::1",
	                        "::",
	                        "fe80::1",
	                        "fd00::1",
	                        "::ffff:10.0.0.1",
	                        "64:ff9b::7f00:1",
	                        "2002:7f00:1::",
	                        "db.internal",
	                        "example.com."})
		CHECK_MESSAGE(net::isPrivateHost(host), host);
	for(const char* host : {"example.com", "8.8.8.8", "172.32.0.1", "100.128.0.1", "2606:4700::1111", "::ffff:8.8.8.8"})
		CHECK_FALSE_MESSAGE(net::isPrivateHost(host), host);
}

TEST_CASE("a private address is refused before the network, and by it") {
	const auto program = shop(R"((operation go "Asks." :get "/"))");
	ConnectionOptions options;
	options.urls["bank"] = "https://169.254.169.254";
	try {
		(void)Connections(options, nullptr).build(*program, "bank.go", json::object());
		FAIL("it was built");
	} catch(const CallFailed& error) {
		CHECK(std::string(error.what()).find("private network") != std::string::npos);
	}
	OutgoingCall call{.connection = "bank", .operation = "go", .method = "GET", .url = "http://127.0.0.1:9/"};
	call.timeoutMs = 2000;
	call.maxBytes = 1000;
	const auto why = [&](const Exchange& exchange, bool again) {
		try {
			(void)exchange(call);
		} catch(const CallFailed& error) {
			CHECK(error.again() == again);
			return std::string(error.what());
		}
		return std::string("it was answered");
	};
	CHECK(why(networkExchange({}), false) ==
	      "bank.go gave no answer: The host is on a private network, which isn't allowed.");
	NetworkOptions allowed;
	allowed.privateHosts = {"127.0.0.1"};
	CHECK(why(networkExchange(allowed), true).find("private") == std::string::npos); // nobody listens there
	call.url = "http://bank.example.com/";                                           // without TLS
	CHECK(why(networkExchange({}), false) != "it was answered");
}
