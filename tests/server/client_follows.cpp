/// @file
/// A client that runs while its server's program changes (RFC 0009 section 10.4): a screen with no window, over a real
/// connection, goes on with the new contract, or says what of it no longer fits.

#include "Changed.hpp"
#include "Opened.hpp"
#include "Parts.hpp"
#include "Served.hpp"

#include <affresco/change/Changes.hpp>
#include <affresco/contract/Contract.hpp>

#include <array>
#include <cstdint>
#include <string>

namespace affresco::serving {

namespace {

using test::call;
using test::Evening;
using test::Opened;
using test::Someone;

/// The next message of a type: what was told meanwhile is passed over. @param who Who hears. @param type It.
/// @return The message.
json awaited(Someone& who, const std::string& type) {
	json message = who.hear();
	while(message.is_object() && message["type"] != type && message["type"] != "refused") message = who.hear();
	REQUIRE_MESSAGE((message.is_object() && message["type"] == type), message.dump());
	return message;
}

/// A restaurant whose owner changes its server while it is open.
struct Kept {
	Kept() { REQUIRE_FALSE(giveKey(evening.infrastructure, "leo", key.key())); }
	/// The owner changes definitions, looks at what that does, and signs it. @param set Each definition's text, by its
	/// place. @return What the change does to the contracts.
	json land(const json& set) const {
		const auto owner = evening.welcomed({{"token", evening.owner}, {"client", "console"}});
		json message = call("propose", 1, {{"message", "A change"}, {"revision", {{"set", set}}}});
		owner->say(message);
		const json shown = awaited(*owner, "checked");
		const std::string saw = change::hashOf(shown);
		message["id"] = 2;
		message["saw"] = saw;
		message["signature"] = key.sign({.server = "osteria",
		                                 .proposal = "",
		                                 .decision = "commit",
		                                 .saw = saw,
		                                 .words = shown["message"],
		                                 .by = "leo"});
		owner->say(message);
		(void)awaited(*owner, "committed");
		return shown["impact"]["contract"]["roles"];
	}

	Evening evening{{}, test::usualDishes(), true};          ///< The restaurant.
	change::SigningKey key{std::array<std::uint8_t, 32>{9}}; ///< The owner's.
};

/// A guest's small screen: the main dishes, what this table asked for, and an order. Its contract is the one the
/// server's files give a guest. @return It.
json guestScreen() {
	json screen = json::parse(R"({
		"format": "affrescoui-screen", "version": 2,
		"state": {"token": "", "code": "", "course": "main", "said": ""},
		"queries": {
			"menu": {"from": "server/menu", "with": {"course": "{{state.course}}"}, "pull": ["name", "price"]},
			"order": {"from": "server/tableOrder", "pull": ["state", "total"]}},
		"actions": {
			"come": [{"signIn": "server", "code": "{{state.code}}"}],
			"order": [{"request": "server.placeOrder", "with": {"lines": [{"dish": "dish_carbonara", "count": 1}]},
			           "onError": [{"set": "state.said", "to": "{{error.message}}"}]}]},
		"root": {"type": "node", "id": "root"}})");
	screen["program"] = {{"guest.lisp",
	                      {{"first-price", "(defn first-price \"The first dish's price.\" [] "
	                                       "(:price (first data.menu)))"}}}};
	screen["connections"]["server"] = {
	    {"server", "http://127.0.0.1:7420"},
	    {"contract", contract::toJson(contract::contractOf(*server::test::osteria(), "guest"))}};
	return screen;
}

/// A guest at table 7, with the menu before them. @param evening The restaurant. @return Their screen, through a
/// pointer: it isn't moved.
std::unique_ptr<Opened> guestAt(const Evening& evening) {
	auto guest = std::make_unique<Opened>(guestScreen(), ".", evening.serving->port());
	(void)guest->await("connection.server.signedOut", "true");
	guest->set("code", evening.code);
	guest->act("come");
	(void)guest->await("data.menu", "Carbonara");
	(void)guest->await("connection.server.state", "live");
	CHECK(guest->value("connection.server.outdated") == "nil");
	return guest;
}

} // namespace

TEST_CASE("a client that runs: a server's new command is there at once, and what was under way goes on") {
	const Kept kept;
	const auto guest = guestAt(kept.evening);
	guest->act("order");
	(void)guest->await("data.order", "1400");
	CHECK(guest->value("connection.server.may.orderAgain") == "nil");

	server::test::Edited next;
	const std::string orders = "/server/program/orders/";
	next.put("orders", "controller.lisp", "orderAgain",
	         "(defcommand orderAgain \"Adds dishes to the table's order once more.\"\n"
	         "  :arguments {:lines (list :required true :maxItems 40 :of order-line)}\n  :returns order\n"
	         "  [lines]\n  (place-order lines))");
	next.replace("orders", "rules.lisp", "ownTable", "payBill]", "payBill orderAgain]");
	next.replace("orders", "rules.lisp", "ownLines", "cancelLine]", "cancelLine orderAgain]");
	const json roles =
	    kept.land({{orders + "controller.lisp/orderAgain", next.text("orders", "controller.lisp", "orderAgain")},
		           {orders + "rules.lisp/ownTable", next.text("orders", "rules.lisp", "ownTable")},
		           {orders + "rules.lisp/ownLines", next.text("orders", "rules.lisp", "ownLines")}});
	CHECK_MESSAGE(roles["guest"]["kind"] == "additive", roles.dump(1));
	guest->act("order"); // while it is told
	(void)guest->await("connection.server.may.orderAgain", "true");
	CHECK(guest->value("connection.server.outdated") == "nil");
	CHECK(guest->value("data.menu").contains("Carbonara")); // it never went away
	(void)guest->await("data.order", "2800");
	CHECK(guest->value("connection.server.waiting") == "0");
	CHECK(guest->value("state.said") == "\"\"");

	// It holds the new contract from here on: what is asked next is answered
	guest->set("course", "dessert");
	(void)guest->await("data.menu", "Tiramisu");
	for(const std::string& error : guest->errors) FAIL_CHECK(error);
}

TEST_CASE("a client that runs: a price in another form isn't shown as if it were the old one, and that is said") {
	const Kept kept;
	const auto guest = guestAt(kept.evening);
	CHECK(guest->value("(first-price)") == "1400");
	server::test::Edited next;
	next.replace("menu", "models.lisp", "dishes", ":version 1",
	             ":version 2 :migrations [{:from 1 :to 2 :steps [{:convert price :with {:amount value :currency "
	             "\"EUR\"} :inverse (:amount value)}]}]");
	next.replace("menu", "models.lisp", "dishes",
	             ":price (integer :minimum 0 :required true :description \"In cents.\")",
	             ":price (object :required true :fields {:amount (integer :minimum 0 :required true) "
	             ":currency (string :maxLength 3 :required true)})");
	const json roles =
	    kept.land({{"/server/program/menu/models.lisp/dishes", next.text("menu", "models.lisp", "dishes")}});
	CHECK_MESSAGE(roles["guest"]["kind"] == "bridged", roles.dump(1));

	// It keeps the contract it has, by which the server still answers it
	const std::string said = guest->await("connection.server.outdated", "price");
	CHECK_MESSAGE(said.contains("osteria has changed since this app was made"), said);
	CHECK_MESSAGE(said.contains("They go on as before"), said);
	CHECK(guest->value("(first-price)") == "1400");
	guest->set("course", "dessert");
	(void)guest->await("data.menu", "Tiramisu");
	CHECK(guest->value("(first-price)") == "700");

	// One that is opened now with the contract of before, which the server never knew by its name, asks for no menu
	Opened late(guestScreen(), ".", kept.evening.serving->port());
	(void)late.await("connection.server.signedOut", "true");
	late.set("code", kept.evening.code);
	late.act("come");
	(void)late.await("connection.server.refused.menu.message", "price");
	(void)late.await("connection.server.state", "live");
	CHECK(late.value("data.menu") == "[]");
	CHECK(late.value("connection.server.outdated.message").contains("They are left out"));
	CHECK_FALSE(late.value("connection.server.refused").contains(":order")); // the rest of it works
	CHECK(late.value("connection.server.may.placeOrder") == "true");
	for(const std::string& error : guest->errors) FAIL_CHECK(error);
	for(const std::string& error : late.errors) FAIL_CHECK(error);
}

} // namespace affresco::serving
