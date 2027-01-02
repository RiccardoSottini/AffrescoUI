/// @file
/// A part of somebody's rights, and the changes of a server that runs: a grant narrows every way in, by asking, by the
/// protocol agents use, by proposing, reviewing and deciding, and no agent decides over any of them.

#include "Agent.hpp"
#include "Changed.hpp"
#include "Served.hpp"

#include <affresco/ask/Model.hpp>
#include <affresco/change/Changes.hpp>
#include <affresco/change/Keys.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

namespace affresco::serving {

namespace {

using test::Agent;
using test::call;
using test::Evening;
using test::HttpClient;
using test::Someone;

/// A model that looks at the table's order, or proposes what it was given, and keeps what it was shown.
class Curious final : public ask::Model {
public:
	ask::Spoken answer(const ask::Prompt& prompt) override {
		const std::scoped_lock lock(mutex_);
		shown_ = prompt.said.back().text;
		if(shown_.starts_with("Our order")) return {.text = R"({"look":"read","query":"tableOrder"})"};
		if(shown_.starts_with("Change it"))
			return {.text = json{{"kind", "proposal"}, {"message", "Allergens."}, {"set", set}}.dump()};
		return {.text = R"({"kind":"words","message":"That is all."})"};
	}
	/// What it was last shown. @return It.
	std::string shown() {
		const std::scoped_lock lock(mutex_);
		return shown_;
	}
	json set; ///< What it proposes.

private:
	std::mutex mutex_;  ///< Guards shown_.
	std::string shown_; ///< See shown().
};

/// A change: dishes say their allergens. @return What to set.
json allergens() {
	return {{"/server/program/menu/models.lisp/dishes",
	         server::test::Edited()
	             .replace("menu", "models.lisp", "dishes", ":left (",
	                      ":allergens (list :of (string) :maxItems 14 :default [])\n           :left (")
	             .text("menu", "models.lisp", "dishes")}};
}

/// Osteria, changed while it runs, and what its people hand on.
struct Handed {
	Handed() { model->set = allergens(); }
	/// Hands a part on. @param secret Whose. @param more The grant. @return `{"place", "token" or "code"}`.
	json give(const std::string& secret, const json& more) const {
		HttpClient client(evening.serving->port());
		const std::string answer =
		    client.ask("POST", "/sign-in/grants",
			           "Authorization: Bearer " + secret + "\r\nContent-Type: application/json\r\n", more.dump());
		REQUIRE_MESSAGE(answer.starts_with("HTTP/1.1 200"), answer);
		return json::parse(answer.substr(answer.find("\r\n\r\n")));
	}
	/// Somebody who came with a part of the owner's rights. @param more The grant. @return They, welcomed.
	std::unique_ptr<Someone> with(const json& more) const {
		return evening.welcomed({{"token", give(evening.owner, more)["token"]}, {"client", "assistant"}});
	}
	/// What somebody is told who proposes the change. @param who They. @return The answer.
	static json propose(Someone& who) {
		who.say(call("propose", 7, {{"message", "Dishes say their allergens."}, {"revision", {{"set", allergens()}}}}));
		return answerTo(who, 7);
	}
	/// The answer to a call. @param who Who called. @param id Its number. @return It.
	static json answerTo(Someone& who, int id) {
		json heard = who.hear();
		while(heard.is_object() && heard.value("id", 0) != id) heard = who.hear();
		REQUIRE(heard.is_object());
		return heard;
	}

	std::shared_ptr<Curious> model = std::make_shared<Curious>(); ///< Who answers what is asked.
	Evening evening{{}, test::usualDishes(), true, model};        ///< The restaurant.
};

} // namespace

TEST_CASE("a part of the owner's rights changes nothing it may not read, and decides nothing") {
	const Handed osteria;
	const auto whole = osteria.with({{"to", "agent/assistant"}});
	const json waits = Handed::propose(*whole);
	REQUIRE_MESSAGE(waits["type"] == "proposed", waits.dump());

	const json parts = {
	    {{"to", "agent/helper"}, {"may", {"read", "propose"}}},
	    {{"to", "agent/reader"}, {"may", {"read", "setPrice"}}}, // it looks at changes, and proposes none
	    {{"to", "agent/cheap"}, {"may", {"read"}}, {"when", "(<= it.total 3000)"}},
	    {{"to", "agent/blind"}, {"may", {"setPrice"}}},
	    {{"to", "agent/few"}, {"runs", 3}},
	    {{"to", "sous-chef"}}, // a person who was handed it isn't the owner either
	};
	for(const json& part : parts) {
		CAPTURE(part.dump());
		const bool reads = !part.contains("when") && part.value("may", json::array({"read"})).dump().contains("read");
		const bool proposes = reads && (!part.contains("may") || part["may"].dump().contains("propose"));
		const auto they = osteria.with(part);
		const json proposed = Handed::propose(*they);
		CHECK_MESSAGE(proposed["type"] == (proposes ? "proposed" : "refused"), proposed.dump());
		they->say(call("review", 8, {{"proposal", waits["proposal"]}}));
		const json shown = Handed::answerTo(*they, 8);
		CHECK_MESSAGE((shown["type"] == "refused") == !reads, shown.dump());
		for(const char* decision : {"accept", "reject"}) {
			they->say(call("decide", 9, {{"proposal", waits["proposal"]}, {"decision", decision}}));
			const json refused = Handed::answerTo(*they, 9);
			CHECK_MESSAGE(refused["type"] == "refused", refused.dump());
			CHECK(refused["kind"] == "rule");
		}
		for(const char* own : {"runs", "traces", "logs", "asks", "proposals", "decisions", "clients"}) {
			they->say(call("read", 10, {{"query", own}}));
			CHECK_MESSAGE((Handed::answerTo(*they, 10)["type"] == "result") == reads, own);
		}
	}
}

TEST_CASE("an agent over its own protocol has what its grant says, and no way to decide") {
	const Handed osteria;
	const auto agent = [&](const json& part) {
		return Agent(osteria.evening, osteria.give(osteria.evening.owner, part)["token"]);
	};
	const json change = {{"message", "Dishes say their allergens."}, {"set", allergens()}};
	Agent whole = agent({{"to", "agent/assistant"}});
	const json waits = whole.tool("propose", change);
	CHECK_MESSAGE(!waits.value("isError", false), waits.dump());
	const std::string rule = "/server/program/menu/rules.lisp/neverOversell";
	CHECK(whole.tool("definition", {{"address", rule}}).dump().contains(":always"));

	const std::string commit = whole.tool("contract")["structuredContent"]["data"]["commit"];
	const json since = whole.tool("changed", {{"since", commit}});
	CHECK_MESSAGE(!since.value("isError", false), since.dump());

	Agent cheap = agent({{"to", "agent/cheap"}, {"may", {"read", "placeOrder"}}, {"when", "(<= it.total 3000)"}});
	Agent blind = agent({{"to", "agent/blind"}, {"may", {"setPrice"}}});
	for(Agent* const one : {&cheap, &blind}) {
		CHECK(one->tool("propose", change)["isError"] == true);
		CHECK_FALSE(one->tool("definition", {{"address", rule}}).dump().contains(":always"));
		CHECK(one->tool("runs")["isError"] == true);
		CHECK(one->tool("changed", {{"since", commit}})["isError"] == true);
	}
	CHECK(blind.tool("menu", {{"course", "main"}})["isError"] == true);
	CHECK(cheap.tool("setPrice", {{"dish", "dish_carbonara"}, {"price", 1}})["isError"] == true);
	for(Agent* const one : {&whole, &cheap, &blind})
		for(const char* name : {"decide", "review", "accept"}) CHECK(one->tool(name, {{"proposal", "p_1"}}).is_null());
}

TEST_CASE("what is asked in words reads and proposes within the grant of whoever asks") {
	const Handed osteria;
	const std::string table = osteria.evening.device();
	const auto guest = osteria.evening.guest();
	guest->say(call("run", 1, {{"command", "placeOrder"}, {"with", server::test::carbonara(3)}, {"key", "a"}}));
	(void)guest->hear("done"); // 42 euros
	guest->say(call("ask", 2, {{"words", "Our order?"}}));
	(void)guest->hear("answer");
	CHECK_MESSAGE(osteria.model->shown().contains("4200"), osteria.model->shown());

	const json cheap = {{"to", "agent/cheap"}, {"may", {"read"}}, {"when", "(<= it.total 3000)"}};
	const auto agent = osteria.evening.welcomed({{"code", osteria.give(table, cheap)["code"]}});
	agent->say(call("ask", 1, {{"words", "Our order?"}}));
	(void)agent->hear("answer");
	CHECK_MESSAGE(!osteria.model->shown().contains("4200"), osteria.model->shown());

	// What the whole table may ask for is sent to the owner; a part of it sends nothing
	agent->say(call("ask", 2, {{"words", "Change it"}}));
	CHECK_FALSE(Handed::answerTo(*agent, 2).contains("proposal"));
	guest->say(call("ask", 3, {{"words", "Change it"}}));
	CHECK(Handed::answerTo(*guest, 3).contains("proposal"));
}

TEST_CASE("a grant that is taken back proposes nothing more, on the connection it has") {
	const Handed osteria;
	const json given = osteria.give(osteria.evening.owner, {{"to", "agent/assistant"}});
	const auto agent = osteria.evening.welcomed({{"token", given["token"]}, {"client", "assistant"}});
	HttpClient client(osteria.evening.serving->port());
	CHECK(client
	          .ask("POST", "/sign-in/grants/take-back",
	               "Authorization: Bearer " + osteria.evening.owner + "\r\nContent-Type: application/json\r\n",
	               json{{"place", given["place"]}}.dump())
	          .starts_with("HTTP/1.1 200"));
	agent->say(call("propose", 1, {{"message", "m"}, {"revision", {{"set", allergens()}}}}));
	for(json heard = agent->hear(); heard.is_object(); heard = agent->hear()) CHECK(heard["type"] != "proposed");
}

TEST_CASE("what a space made becomes the server's as a change like any other, which the space never decides") {
	const Handed osteria;
	const change::SigningKey key{std::array<std::uint8_t, 32>{9}};
	REQUIRE_FALSE(giveKey(osteria.evening.infrastructure, "leo", key.key()));
	const json adopt = {{"do", "adopt"}, {"space", "kitchen"}, {"area", "kitchen"}};
	const auto cook = osteria.evening.kitchen();
	cook->say(call("space", 1, adopt));
	CHECK(cook->hear("refused")["rule"] == "owner");
	const auto agent = osteria.with({{"to", "agent/assistant"}});
	agent->say(call("space", 1, adopt));
	CHECK(agent->hear("refused")["rule"] == "person");

	// The owner asks for it: it waits, and the kitchen, whose it was, can neither look at it nor decide
	const auto leo = osteria.evening.welcomed({{"token", osteria.evening.owner}, {"client", "console"}});
	json waiting = adopt;
	waiting["wait"] = true;
	leo->say(call("space", 2, waiting));
	const json proposed = Handed::answerTo(*leo, 2);
	REQUIRE_MESSAGE(proposed["type"] == "proposed", proposed.dump());
	CHECK_MESSAGE(proposed.dump().contains("kitchen"), proposed.dump());
	cook->say(call("decide", 3, {{"proposal", proposed["proposal"]}, {"decision", "accept"}}));
	CHECK(cook->hear("refused")["kind"] == "rule");
	cook->say(call("run", 4, {{"command", "addPrep"}, {"key", "a"}, {"with", {{"what", "Basil"}}}}));
	CHECK(cook->hear("refused")["kind"] == "missing"); // nothing has changed yet

	// What the owner may change alone is shown to them first, and is made when they sign what they saw
	leo->say(call("space", 5, adopt));
	const json shown = Handed::answerTo(*leo, 5);
	REQUIRE_MESSAGE(shown["type"] == "checked", shown.dump());
	json again = adopt;
	const std::string saw = change::hashOf(shown);
	again["saw"] = saw;
	again["signature"] = key.sign({.server = "osteria",
	                               .proposal = "",
	                               .decision = "commit",
	                               .saw = saw,
	                               .words = shown["message"],
	                               .by = "leo"});
	leo->say(call("space", 6, again));
	const json landed = Handed::answerTo(*leo, 6);
	REQUIRE_MESSAGE(landed["type"] == "committed", landed.dump());
	cook->say(call("run", 7, {{"command", "addPrep"}, {"key", "b"}, {"with", {{"what", "Basil"}}}}));
	CHECK(Handed::answerTo(*cook, 7)["type"] == "done");
	const auto guest = osteria.evening.guest();
	guest->say(call("read", 1, {{"query", "toPrepare"}}));
	CHECK(guest->hear("refused")["kind"] == "missing");
}

} // namespace affresco::serving
