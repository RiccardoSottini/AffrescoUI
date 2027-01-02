/// @file
/// A client that is changed to ask for what its people aren't offered (affresco/change/Changes.hpp): refused where it
/// could never work, and said where its code only names it.

#include "Asked.hpp"

using namespace affresco;
using namespace affresco::server::test;
using affresco::server::Viewer;

namespace {

/// The guests' client and the kitchen's, as they are. @return They.
json clients() {
	const json data = {{"connections", {{"osteria", {{"server", "http://127.0.0.1:7420"}}}}},
	                   {"queries", {{"menu", {{"from", "osteria/menu"}}}}}};
	return {{"guest", {{"program", json::object()}, {"data", data}}},
	        {"kitchen", {{"program", json::object()}, {"data", data}}}};
}

/// A client's query is from another of the server's. @param client The client. @param query The query.
/// @return The revision.
json asks(const std::string& client, const std::string& query) {
	return {{"set", {{"/clients/" + client + "/data/queries/tonight", {{"from", "osteria/" + query}}}}}};
}

} // namespace

TEST_CASE("a client that would ask for what its people aren't offered is refused, with a sentence") {
	Asked asked(osteria()->document(), clients());
	Viewer guest = Room::guest(7);
	guest.agent = "mcp";
	for(const Viewer& viewer : {guest, asked.assistant, asked.owner}) {
		const json refused = asked.propose(viewer, "What is ordered tonight", asks("guest", "tonight"));
		CHECK_MESSAGE(refused["kind"] == "missing", refused.dump());
		CHECK(refused["message"] == "The client guest asks for osteria/tonight, which a guest isn't offered.");
		CHECK(asked.propose(viewer, "x", asks("guest", "nothing"))["message"] ==
		      "The client guest asks for osteria/nothing, which a guest isn't offered."); // that it isn't there is no
		                                                                                  // news
	}
	// What the kitchen is offered isn't a guest's to learn
	CHECK(asked.propose(guest, "x", asks("kitchen", "nothing"))["message"] == "The change can't be made so.");
	CHECK(asked.propose(asked.assistant, "Tonight", asks("kitchen", "kitchenBoard"))["type"] == "proposed");
	CHECK(asked.propose(guest, "The order", asks("guest", "tableOrder"))["type"] == "proposed");
	// Nor is it let in as a part
	const json shown = asked.allergens();
	const json part = asked.changes.take(asked.assistant, {{"type", "propose"},
	                                                       {"id", 3},
	                                                       {"onto", shown["proposal"]},
	                                                       {"message", "And tonight"},
	                                                       {"revision", asks("guest", "tonight")}});
	CHECK(part["kind"] == "missing");
	// With a change of the server it is said, as the rule they lack may be the owner's next part
	json both = Asked::dearer();
	both["set"].update(asks("guest", "tonight")["set"]);
	const json waits = asked.propose(asked.assistant, "Tonight for guests", both);
	REQUIRE_MESSAGE(waits["type"] == "proposed", waits.dump());
	CHECK(waits["asks"].dump().contains("The client guest asks for osteria/tonight, which a guest isn't offered."));
}

TEST_CASE("a client whose code names what its people aren't offered is said so in the review") {
	Asked asked(osteria()->document(), clients());
	const auto proposed = [&](const std::string& code) {
		return asked
		    .propose(asked.assistant, "A button",
		             {{"set", {{"/clients/guest/program/order.lisp/close", code}}}})["asks"]
		    .dump();
	};
	CHECK(proposed("(defn close [] (when (may? osteria/endDay) (osteria/endDay)))")
	          .contains("The client guest names osteria/endDay, which a guest isn't offered."));
	CHECK(proposed("(defn close [] (request \"osteria.endDay\" :with {}))").contains("osteria/endDay"));
	CHECK_FALSE(proposed("(defn close \"As osteria/endDay does.\" [] (osteria/payBill)) ; osteria/tonight")
	                .contains("isn't offered"));
}

TEST_CASE("a client that is left with a query its people lose is said so") {
	Asked asked(osteria()->document(), clients());
	Edited edited;
	edited.replace("menu", "rules.lisp", "menuIsOpen", ":who guest", ":who kitchen");
	const json shown = asked.propose(
	    asked.owner, "No menu",
	    {{"set", {{"/server/program/menu/rules.lisp/menuIsOpen", edited.text("menu", "rules.lisp", "menuIsOpen")}}}});
	CHECK_MESSAGE(shown.dump().contains("The client guest asks for osteria/menu, which a guest isn't offered."),
	              shown.dump(1).substr(0, 2000));
}
