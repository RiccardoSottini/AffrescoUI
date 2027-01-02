/// @file
/// What somebody is told of a change, and who adds to it (affresco/change/Changes.hpp): no more than they may read any
/// other way, and no more proposals than one person may leave for the others to decide.

#include "Asked.hpp"

#include <set>

using namespace affresco;
using namespace affresco::server::test;
using affresco::server::Viewer;

namespace {

/// Where the staff's model is.
constexpr const char* staffAt = "/server/program/people/models.lisp/staff";

/// The example whose staff have a pin, kept from agents. @param bound What the pin's type says besides.
/// @return An edit of it.
Edited withPins(const std::string& bound = "") {
	Edited edited;
	edited.replace("people", "models.lisp", "staff", ":role (enum",
	               ":pin (integer :private true" + bound + ") :role (enum");
	return edited;
}

/// A bound on everybody's pin. @param bound It. @return The revision.
json bounded(const std::string& bound) {
	return {{"set", {{staffAt, withPins(bound).text("people", "models.lisp", "staff")}}}};
}

/// Somebody who works there, whose pin is 3333. @param asked The server.
void hireAda(Asked& asked) {
	asked.room.give("staff", {{"id", "s1"}, {"person", "ada"}, {"name", "Ada"}, {"role", "kitchen"}, {"pin", 3333}});
}

/// A function that does nothing to anybody. @param name Its name. @return The revision.
json harmless(const std::string& name) {
	return {{"set", {{"/server/program/menu/service.lisp/" + name, "(defn " + name + " \"One.\" [] 1)"}}}};
}

/// Somebody at a table, through an assistant: what they have to propose with. @param table The table.
/// @param agent The assistant's name. @return They.
Viewer guest(int table, const std::string& agent = "mcp") {
	Viewer made = Room::guest(table);
	made.agent = agent;
	return made;
}

/// The keys of an answer. @param answer It. @return They.
std::set<std::string> keysOf(const json& answer) {
	std::set<std::string> keys;
	for(const auto& [key, value] : answer.items()) keys.insert(key);
	return keys;
}

} // namespace

TEST_CASE("who doesn't keep the app is told that their change was sent, and nothing of the app or its records") {
	Asked asked(withPins().source());
	hireAda(asked);
	const Viewer table = guest(7);
	json fits = asked.propose(table, "Pins are short", bounded(" :maximum 9999"));
	const json not_ = asked.propose(table, "Pins are short", bounded(" :maximum 10"));
	REQUIRE_MESSAGE(fits["type"] == "proposed", fits.dump(1));
	CHECK(keysOf(fits) == std::set<std::string>{"type", "id", "proposal", "message"});
	fits["proposal"] = not_["proposal"]; // but for its name, the same answer
	CHECK(fits == not_);
	const json checked = asked.changes.take(
	    table,
	    {{"type", "propose"}, {"id", 2}, {"message", "m"}, {"check", true}, {"revision", bounded(" :maximum 10")}});
	CHECK(keysOf(checked) == std::set<std::string>{"type", "id", "message"});

	// Why a change can't be made quotes the program, and a migration that fails quotes a record
	const json wrong =
	    asked.propose(table, "Wrong", {{"set", {{staffAt, "(defmodel staff \"x\" :fields {:a (nothing)})"}}}});
	CHECK(wrong ==
	      json{{"type", "refused"}, {"id", 1}, {"kind", "shape"}, {"message", "The change can't be made so."}});
	// And nobody else's is theirs to look at, nor is their own, which says what was there
	for(const json& one : {fits, not_})
		CHECK(asked.changes.take(table, {{"type", "review"}, {"proposal", one["proposal"]}})["kind"] == "rule");
	// Whoever decides is shown all of it, and it quotes no record
	const json shown = asked.changes.take(asked.owner, {{"type", "review"}, {"proposal", not_["proposal"]}});
	REQUIRE_MESSAGE(shown["type"] == "proposed", shown.dump(1));
	CHECK(shown["fits"] == false);
	CHECK(shown["changes"][0]["was"].get<std::string>().contains("defmodel staff"));
	CHECK_MESSAGE(!shown.dump().contains("3333"), shown.dump(1));
	CHECK_MESSAGE(!shown.dump().contains("Ada"), shown.dump(1));
}

TEST_CASE("an assistant isn't told what the records say of a field that is kept from it") {
	Asked asked(withPins().source());
	hireAda(asked);
	const json wide = asked.propose(asked.assistant, "Pins are short", bounded(" :maximum 9999"));
	const json tight = asked.propose(asked.assistant, "Pins are short", bounded(" :maximum 3332"));
	for(const json& told : {wide, tight}) {
		REQUIRE_MESSAGE(told["type"] == "proposed", told.dump(1));
		CHECK_FALSE(told.contains("fits"));
		CHECK(told["impact"]["data"]["collections"].empty());
		CHECK_FALSE(told["asks"].dump().contains("fit"));
	}
	CHECK(wide["impact"]["data"] == tight["impact"]["data"]);
	// The owner's review of the same is whole, and what they sign is what they were shown
	const json shown = asked.changes.take(asked.owner, {{"type", "review"}, {"proposal", wide["proposal"]}});
	CHECK(shown["impact"]["data"]["collections"].size() == 1);
	CHECK(shown["saw"] != wide["saw"]);
	CHECK(asked.decide(asked.owner, shown, "accept")["type"] == "committed");
	// What an assistant may read whole, it is told
	const json dishes = asked.allergens();
	CHECK_MESSAGE(dishes["impact"]["data"]["says"].get<std::string>().contains("(3 records)"),
	              dishes["impact"].dump(1));
}

TEST_CASE("a proposal is added to by whoever it is from, and by those who decide, and says by whom") {
	Asked asked;
	const json shown = asked.propose(asked.assistant, "First", harmless("first-of-all"));
	REQUIRE_MESSAGE(shown["type"] == "proposed", shown.dump());
	const auto add = [&](const Viewer& viewer, const std::string& name) {
		return asked.changes.take(viewer, {{"type", "propose"},
		                                   {"id", 3},
		                                   {"onto", shown["proposal"]},
		                                   {"message", "And " + name},
		                                   {"revision", harmless(name)}});
	};
	for(const Viewer& other : {guest(7), guest(7, "assistant")}) { // somebody else's, of the same name too
		const json refused = add(other, "two");
		CHECK_MESSAGE(refused["kind"] == "missing", refused.dump());
		const json nothing = asked.changes.take(
		    other,
		    {{"type", "propose"}, {"id", 3}, {"onto", "p_99"}, {"message", "And two"}, {"revision", harmless("two")}});
		CHECK(refused == nothing); // whether it is there isn't said either
	}
	REQUIRE(add(asked.assistant, "three")["type"] == "proposed");
	const json both = add(asked.partner, "four"); // who reviews, in their own name
	REQUIRE_MESSAGE(both["type"] == "proposed", both.dump(1));
	REQUIRE(both["parts"].size() == 3);
	CHECK(both["parts"][0]["author"] == "agent/assistant of anna");
	CHECK(both["parts"][2]["author"] == "owner/bruno");
}

TEST_CASE("nobody who decides nothing takes the room or the time that others' proposals need") {
	Asked asked;
	const auto limited = [](const json& answer) { return answer.value("kind", "") == "limit"; };
	using change::ProposingLimits;
	const Viewer one = guest(7), other = guest(7, "helper"); // a person and all their assistants are one
	for(std::size_t i = 0; i < ProposingLimits::openEach; ++i)
		REQUIRE(asked.propose(i == 0 ? other : one, "m", harmless("g" + std::to_string(i)))["type"] == "proposed");
	CHECK(limited(asked.propose(one, "m", harmless("more"))));
	CHECK(limited(asked.propose(other, "m", harmless("more"))));
	// Somebody else isn't held by it, until there are as many as can be looked at
	int table = 8;
	std::size_t open = ProposingLimits::openEach;
	while(open < ProposingLimits::open) {
		REQUIRE(asked.propose(guest(table), "m", harmless("t" + std::to_string(table)))["type"] == "proposed");
		++table;
		++open;
	}
	CHECK(limited(asked.propose(guest(table), "m", harmless("late"))));
	CHECK(asked.propose(asked.assistant, "m", harmless("ours"))["type"] == "proposed"); // the owner's are never held up
	// What is refused counts too, and an hour later it is forgotten
	const Viewer busy = guest(99);
	const json nothing = {{"set", {{"no address", "z"}}}};
	for(std::size_t i = 0; i < ProposingLimits::eachHour; ++i) {
		const json answer = asked.propose(busy, "m", nothing);
		CHECK_MESSAGE(answer["type"] == "refused", i, answer.dump());
	}
	CHECK(asked.propose(busy, "m", nothing)["message"].get<std::string>().contains("in an hour"));
	*asked.room.clock += 3'600'001;
	CHECK_FALSE(asked.propose(busy, "m", nothing)["message"].get<std::string>().contains("in an hour"));
}
