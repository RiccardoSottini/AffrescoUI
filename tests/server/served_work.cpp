/// @file
/// A server served whole (apps/server/serve): its work is done beside those who ask, and its HTTP binding shares their
/// sessions. Osteria's payment provider and printer are answered here.

#include "Osteria.hpp"
#include "Served.hpp"

#include <string>

namespace affresco::serving {

namespace {

using affresco::test::until;
using test::call;
using test::Evening;
using test::HttpClient;

/// Two carbonara, for table 7. @param guest Who orders. @return The order's id.
std::string ordered(test::Someone& guest) {
	guest.say(call("run", 1, {{"command", "placeOrder"}, {"key", "k1"}, {"with", server::test::carbonara()}}));
	return guest.hear("done")["value"]["id"];
}

/// The header of whoever brings a token or a session. @param secret It. @return The line.
std::string bearer(const std::string& secret) { return "Authorization: Bearer " + secret + "\r\n"; }

/// A cookie's value in an answer. @param answer The answer. @param name The cookie. @return `name=value`.
std::string cookieIn(const std::string& answer, const std::string& name) {
	const std::size_t at = answer.find(name + "=");
	return at == std::string::npos ? "" : answer.substr(at, answer.find(';', at) - at);
}

} // namespace

TEST_CASE("served work: an order's ticket is printed, a bill is paid step by step, and the table watches it") {
	const Evening osteria;
	const auto guest = osteria.guest();
	guest->say(call("watch", 9, {{"query", "tableOrder"}, {"pull", {"state", "total"}}}));
	(void)guest->hear("result");
	const std::string order = ordered(*guest);
	(void)guest->hear("change");
	CHECK(until([&] { return osteria.elsewhere.calls("print").size() == 1; }));
	guest->say(call("run", 2, {{"command", "payBill"}, {"key", "k2"}}));
	(void)guest->hear("done");
	const json gone = guest->hear("change"); // written by the work, on its own thread: the open order is no more
	CHECK(gone["id"] == 9);
	CHECK(gone["patch"][0]["value"].is_null());
	CHECK(until([&] { return osteria.elsewhere.calls("print").size() == 2; })); // the receipt
	const auto charges = osteria.elsewhere.calls("charge");
	REQUIRE(charges.size() == 1);
	CHECK(json::parse(charges[0].body)["amount"] == 2800);

	HttpClient owner(osteria.serving->port());
	const std::string read = owner.ask("GET", "/api/nodes/" + order, bearer(osteria.owner));
	CHECK(read.contains("\"state\":\"paid\""));
}

TEST_CASE("served work: the clock closes the day, once") {
	Evening osteria;
	const auto guest = osteria.guest();
	(void)ordered(*guest);
	guest->say(call("run", 2, {{"command", "payBill"}, {"key", "k2"}}));
	(void)guest->hear("done");
	REQUIRE(until([&] { return osteria.elsewhere.calls("print").size() == 2; }));
	data::Store records(osteria.folder.path / "osteria.sqlite"); // as another process sees them
	const auto closed = [&] {
		json days = json::array();
		for(const data::JournalEntry& entry : records.journal(1000))
			if(entry.collection == "days") days.push_back(entry.after);
		return days;
	};
	CHECK(closed().empty());
	osteria.clock += std::int64_t{9} * 3'600'000; // half past five in the morning, in Rome
	CHECK(until([&] { return closed().size() == 1; }));
	MESSAGE(closed().dump());
}

TEST_CASE("served http: a page's cookie, a device's session and a token are the same people as on the live binding") {
	const Evening osteria;
	const std::uint16_t port = osteria.serving->port();
	const std::string origin = "Origin: http://127.0.0.1:" + std::to_string(port) + "\r\n";
	const std::string typed = "Content-Type: application/json\r\n";
	HttpClient page(port);
	const std::string cookie = cookieIn(
	    page.ask("POST", "/sign-in", origin + typed, json{{"code", osteria.code}}.dump()), "affrescoui_session");
	REQUIRE_FALSE(cookie.empty());
	const std::string signedIn = "Cookie: " + cookie + "\r\n";
	CHECK(page.ask("GET", "/api/menu").contains(" 401 "));
	CHECK(page.ask("GET", "/api/menu", signedIn).contains("Carbonara"));
	CHECK(page.ask("GET", "/api/menu", bearer("a guess")).contains(" 401 "));
	CHECK(page.ask("GET", "/api/kitchenBoard", bearer(osteria.token)).contains(" 200 "));
	CHECK(page.ask("GET", "/api/openapi.json", signedIn).contains("\"openapi\""));

	const auto kitchen = osteria.kitchen();
	kitchen->say(call("watch", 1, {{"query", "kitchenBoard"}}));
	(void)kitchen->hear("result");
	const std::string placed =
	    page.ask("POST", "/api/placeOrder", origin + typed + signedIn + "Idempotency-Key: k1\r\n",
		         server::test::carbonara().dump());
	CHECK(placed.contains(" 200 "));
	CHECK(kitchen->hear("change")["patch"].size() == 1);

	const std::string device =
	    page.ask("POST", "/sign-in", origin + typed, json{{"code", osteria.code}, {"device", true}}.dump());
	const std::string session = json::parse(device.substr(device.find("\r\n\r\n")))["session"];
	CHECK(page.ask("GET", "/api/tableOrder", bearer(session)).contains("2800"));
	const json welcome = [&] {
		test::Someone someone(port, {{"session", session}});
		return someone.hear("welcome");
	}();
	const std::string contract = page.ask("GET", "/api/contract", signedIn);
	CHECK(contract.contains("\"commit\":" + welcome["contract"].dump()));

	HttpClient stream(port); // it ends when its session does
	(void)stream.send(stream.request("GET", "/api/tableOrder", signedIn + "Accept: text/event-stream\r\n"));
	CHECK(stream.readTo("event: result").contains(" 200 "));
	(void)page.ask("POST", "/sign-out", origin + typed + signedIn, "{}");
	CHECK(stream.closed());
	CHECK(page.ask("GET", "/api/menu", signedIn).contains(" 401 "));
}

} // namespace affresco::serving
