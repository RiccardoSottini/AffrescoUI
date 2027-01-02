/// @file
/// A running app changed: several authors on one proposal, what lands, and taking it back
/// (affresco/change/Changes.hpp).

#include "Asked.hpp"

using namespace affresco;
using namespace affresco::server::test;

namespace {

/// A guest's client, small. @return It, under its name.
json clients() {
	return {
	    {"guest",
		 {{"program",
		   {{"menu.lisp",
		     {{"dish-row", "(defview dish-row [dish] [:text (:name dish)])"}, {"title", "(defn title [] \"Menu\")"}}}}},
		  {"strings", {{"en", {{"menu", "Menu"}}}}}}}};
}

/// The rule that lets guests read allergens. @return The revision.
json allergensRule() {
	Edited edited;
	return {{"set",
	         {{"/server/program/menu/rules.lisp/menuIsOpen",
	           edited.replace("menu", "rules.lisp", "menuIsOpen", "price photo", "price photo allergens")
	               .text("menu", "rules.lisp", "menuIsOpen")}}}};
}

} // namespace

TEST_CASE("an assistant and the owner on one proposal, decided and taken back") {
	Asked asked(osteria()->document(), clients());
	Edited edited;
	edited.replace("menu", "models.lisp", "dishes", ":fields {",
	               ":fields {:allergens (list :of (string :maxLength 20)) ");
	const json revision = {{"set",
	                        {{"/server/program/menu/models.lisp/dishes", edited.text("menu", "models.lisp", "dishes")},
	                         {"/clients/guest/program/menu.lisp/dish-row",
	                          "(defview dish-row [dish] [:text (:name dish) (:allergens dish)])"},
	                         {"/clients/guest/program/menu.lisp/without", "(defstate without [])"},
	                         {"/clients/guest/strings/en/without", "Without"}}}};
	const json shown = asked.propose(asked.assistant, "Allergens on dishes", revision);
	REQUIRE_MESSAGE(shown["type"] == "proposed", shown.dump(1));
	CHECK(shown["impact"]["view"] == 1);
	CHECK(shown["impact"]["state"] == 1);
	CHECK(shown["impact"]["access"]["widened"] == false);
	CHECK(shown["evidence"]["access"]["verdict"] == "proven");
	CHECK_MESSAGE(
	    shown["asks"].dump().contains("The rule menuIsOpen lets a guest read only some fields of dishes. They "
		                              "won't see 'allergens' until it is added to that rule."),
	    shown["asks"].dump(1));
	CHECK_MESSAGE(shown["impact"]["data"]["says"].get<std::string>().contains("(3 records)"),
	              shown["impact"]["data"].dump());

	const json both = asked.changes.take(asked.owner, {{"type", "propose"},
	                                                   {"id", 3},
	                                                   {"onto", shown["proposal"]},
	                                                   {"message", "Guests may read a dish's allergens"},
	                                                   {"revision", allergensRule()}});
	REQUIRE_MESSAGE(both["type"] == "proposed", both.dump(1));
	REQUIRE(both["parts"].size() == 2);
	CHECK(both["parts"][0]["author"] == "agent/assistant of anna");
	CHECK(both["parts"][0]["decision"] == "ask");
	CHECK(both["parts"][1]["author"] == "owner/anna");
	CHECK(both["parts"][1]["decision"] == "allow");
	CHECK(both["impact"]["access"]["more"] == json::array({"A guest may now read dishes: allergens."}));
	CHECK(both["impact"]["contract"]["kind"] == "additive");

	const json committed = asked.decide(asked.owner, both, "accept", "Good");
	REQUIRE_MESSAGE(committed["type"] == "committed", committed.dump(1));
	CHECK(json(asked.room.server.program().commit()) == committed["commit"]);
	asked.room.store.update("dishes", "dish_carbonara", {{"allergens", {"egg", "milk"}}}, "test");
	const json menu = done(asked.room.read(Room::guest(7), "menu")).value;
	CHECK_MESSAGE(menu.dump().contains("egg"), menu.dump(1));
	REQUIRE(asked.changes.decisions().size() == 1);
	CHECK(asked.changes.decisions()[0]["review"]["changes"].size() == 5);
	const json& toGuest = asked.told.back();
	CHECK(toGuest["type"] == "revision");
	CHECK(toGuest["set"].contains("/program/menu.lisp/dish-row"));
	CHECK(asked.told.front()["type"] == "contract");

	// A week later the owner takes it back: the program and the clients go back, and the values are kept aside
	const json back = {{"type", "propose"}, {"id", 5}, {"revert", committed["commit"]}};
	const json review = asked.changes.take(asked.owner, back);
	REQUIRE_MESSAGE(review["type"] == "checked", review.dump(1));
	CHECK(review["impact"]["model"][0]["class"] == "destructive");
	CHECK(review["impact"]["access"]["widened"] == false);
	CHECK(review["asks"].dump().contains("kept aside"));
	const json reverted = asked.changes.take(asked.owner, asked.signedFor(asked.owner, review, back));
	REQUIRE_MESSAGE(reverted["type"] == "committed", reverted.dump(1));
	CHECK_FALSE(done(asked.room.read(Room::guest(7), "menu")).value.dump().contains("egg"));
	CHECK(asked.changes.app()["clients"] == clients());
	CHECK(asked.changes.app()["program"] == osteria()->document()["program"]);

	// And again: what was typed in meanwhile was never lost
	const json again = {{"type", "propose"}, {"id", 6}, {"revert", reverted["commit"]}};
	const json third =
	    asked.changes.take(asked.owner, asked.signedFor(asked.owner, asked.changes.take(asked.owner, again), again));
	REQUIRE_MESSAGE(third["type"] == "committed", third.dump(1));
	CHECK(done(asked.room.read(Room::guest(7), "menu")).value.dump().contains("egg"));
}

TEST_CASE("sent back with words, amended, rejected") {
	Asked asked;
	const json shown = asked.allergens();
	CHECK(asked.decide(asked.owner, shown, "sendBack")["kind"] == "shape"); // without a word
	CHECK(asked.decide(asked.owner, shown, "sendBack", "Only for mains")["type"] == "sentBack");
	CHECK(asked.told.back() == json{{"type", "sentBack"},
	                                {"proposal", shown["proposal"]},
	                                {"to", "agent/assistant of anna"},
	                                {"words", "Only for mains"}});
	const json amended = asked.changes.take(
	    asked.assistant,
	    {{"type", "propose"}, {"onto", shown["proposal"]}, {"message", "Dearer"}, {"revision", Asked::dearer()}});
	REQUIRE(amended["type"] == "proposed");
	CHECK(amended["saw"] != shown["saw"]);
	CHECK(asked.decide(asked.owner, amended, "reject", "No")["type"] == "rejected");
	CHECK(asked.changes.history().proposals().empty());
	CHECK(asked.changes.program()->commit() == asked.first);
	CHECK(asked.changes.decisions().size() == 2);
}

TEST_CASE("the evidence a host gathers is in what is shown, and in what is signed") {
	Asked asked;
	change::Host host = asked.host();
	int gathered = 0;
	host.evidence = [&](const change::Question& question) {
		++gathered;
		CHECK(question.addresses == std::vector<std::string>{"/server/program/menu/controller.lisp/menu"});
		return json{{"cases", {{"verdict", "sampled"}, {"says", "8 cases, 8 hold"}}}, {"access", "forged"}};
	};
	change::Changes changes(change::appOf(osteria()->document()), host);
	const json message = {{"type", "propose"}, {"id", 1}, {"message", "Dearer"}, {"revision", Asked::dearer()}};
	const change::Turn turn = changes.begin(asked.assistant, message);
	REQUIRE(turn.gather);
	const json evidence = turn.gather();
	const json shown = turn.finish(evidence);
	CHECK(shown["evidence"]["cases"]["verdict"] == "sampled");
	CHECK(shown["evidence"]["access"]["verdict"] == "proven");
	CHECK(shown["saw"] == change::hashOf(shown));
	const json again = changes.take(asked.owner, {{"type", "review"}, {"proposal", shown["proposal"]}});
	CHECK(again["saw"] == shown["saw"]);
	CHECK(gathered == 1);
}

TEST_CASE("who would break is counted from who was seen") {
	Asked asked;
	remote::Uses list;
	list.read("menu", {"price"});
	change::Uses& known = asked.changes.uses();
	CHECK_FALSE(known.has("tablet 1", "kitchen", "guest", list.hash(), evening));
	CHECK_FALSE(known.said("tablet 1", "kitchen", "guest", list.hash(), list.toJson(), evening));
	known.called("scraper", "a script", "guest", "queries.menu", evening);
	CHECK(known.has("old", "kitchen", "guest", list.hash(), evening - std::int64_t{40} * 86'400'000));
	const json gone = {{"remove", json::array({"/server/program/menu/controller.lisp/menu"})}};
	const json shown = asked.propose(asked.owner, "No menu", gone);
	if(shown["type"] == "refused") return; // something else in the example needs it: nothing to count
	const json uses = shown["impact"]["contract"]["roles"]["guest"]["uses"];
	CHECK_MESSAGE(uses["clients"]["known"] == 1, uses.dump(1));
	CHECK(uses["clients"]["break"] == 1);
	CHECK(uses["callers"]["break"] == 1);
	const change::Uses kept = change::Uses::fromJson(asked.changes.uses().toJson());
	CHECK(kept.toJson() == asked.changes.uses().toJson());
	CHECK(change::Uses::fromJson({{"lists", 1}, {"callers", {{"x", {{"day", "never"}}}}}}).toJson() ==
	      change::Uses().toJson());
}

TEST_CASE("the history goes on where it was, with its decisions and its open proposals") {
	const std::filesystem::path folder = std::filesystem::temp_directory_path() / "affrescoui-change-history";
	std::filesystem::remove_all(folder);
	std::string commit;
	Asked asked;
	const change::Host host = asked.host();
	{
		change::Changes changes(change::appOf(osteria()->document()), host);
		changes.openHistory(folder);
		const json message = {{"type", "propose"}, {"id", 1}, {"message", "Dearer"}, {"revision", Asked::dearer()}};
		const json shown = changes.take(asked.owner, message);
		CHECK(changes.take(asked.owner, asked.signedFor(asked.owner, shown, message))["type"] == "committed");
		CHECK(changes.take(asked.assistant,
		                   {{"type", "propose"}, {"message", "Fewer"}, {"revision", Asked::dearer()}})["type"] ==
		      "refused"); // it changes nothing any more
		commit = changes.program()->commit();
	}
	change::Changes later(change::appOf(osteria()->document()), host);
	CHECK(later.openHistory(folder).loaded);
	CHECK(later.program()->commit() == commit);
	CHECK(later.decisions().size() == 1);
	std::filesystem::remove_all(folder);
}
