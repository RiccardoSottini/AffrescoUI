/// @file
/// What a change of a running app must be refused (affresco/change/Changes.hpp).

#include "Asked.hpp"

using namespace affresco;
using namespace affresco::server::test;

TEST_CASE("an agent never decides, whoever it acts for") {
	Asked asked;
	const std::string proposal = asked.allergens()["proposal"];
	const json refusal = asked.changes.take(
	    asked.assistant,
	    {{"type", "decide"}, {"id", 9}, {"proposal", proposal}, {"decision", "accept"}, {"saw", "sha256:0"}});
	CHECK(refusal["type"] == "refused");
	CHECK(refusal["kind"] == "rule");
	CHECK(refusal["message"].get<std::string>().contains("An agent never decides"));
	// Nor with the owner's own signature on what it read
	const json shown = asked.changes.take(asked.assistant, {{"type", "review"}, {"proposal", proposal}});
	REQUIRE(shown["type"] == "proposed");
	CHECK(asked.decide(asked.assistant, shown, "accept")["kind"] == "rule");
	CHECK(asked.changes.program()->commit() == asked.first);
}

TEST_CASE("nobody accepts what they wrote") {
	Edited edited;
	edited.replace("", "index.server.lisp", "osteria", ":allow [owner]", ":allow []");
	Asked asked(edited.source());
	const json shown = asked.propose(asked.owner, "Dearer", Asked::dearer());
	REQUIRE_MESSAGE(shown["type"] == "proposed", shown.dump(1));
	const json refusal = asked.decide(asked.owner, shown, "accept");
	CHECK(refusal["type"] == "refused");
	CHECK(refusal["kind"] == "rule");
	server::Viewer cook = asked.owner; // the same person, in another of their roles
	cook.roles = {"kitchen", "owner"};
	CHECK(asked.decide(cook, shown, "accept")["type"] == "refused");
	CHECK(asked.changes.program()->commit() == asked.first);
	const json accepted = asked.decide(asked.partner, shown, "accept");
	CHECK_MESSAGE(accepted["type"] == "committed", accepted.dump(1));
}

TEST_CASE("a decision is pinned to what was shown") {
	Asked asked;
	const json shown = asked.allergens();
	json stale = shown;
	stale["asks"] = json::array(); // a review that leaves something out hashes to something else
	CHECK(asked.decide(asked.owner, stale, "accept")["kind"] == "behind");
	// The proposal grows after it was looked at
	const json grown = asked.changes.take(asked.assistant, {{"type", "propose"},
	                                                        {"id", 3},
	                                                        {"onto", shown["proposal"]},
	                                                        {"message", "And dearer"},
	                                                        {"revision", Asked::dearer()}});
	REQUIRE_MESSAGE(grown["type"] == "proposed", grown.dump(1));
	const json refusal = asked.decide(asked.owner, shown, "accept");
	CHECK(refusal["kind"] == "behind");
	CHECK(refusal["instead"] == json{{"type", "review"}, {"proposal", shown["proposal"]}});
	// And so does the app under it
	const json own = asked.propose(asked.owner, "A cheaper limit", Asked::limit());
	REQUIRE_MESSAGE(asked.land(asked.owner, own, Asked::limit())["type"] == "committed", own.dump(1));
	CHECK(asked.decide(asked.owner, grown, "accept")["kind"] == "behind");
}

TEST_CASE("a decision is signed by whoever takes it, for that decision only") {
	Asked asked;
	const json shown = asked.allergens();
	const json message = asked.decision(asked.owner, shown, "accept");
	const auto refused = [&](const json& sent) {
		const json answer = asked.changes.take(asked.owner, sent);
		return answer["type"] == "refused" && answer["kind"] == "signIn";
	};
	json unsigned_ = message;
	unsigned_.erase("signature");
	CHECK(refused(unsigned_));
	json rejecting = asked.decision(asked.owner, shown, "reject");
	json turned = message;
	turned["signature"] = rejecting["signature"]; // of a rejection
	CHECK(refused(turned));
	json said = message;
	said["words"] = "Fine";
	CHECK(refused(said));
	json others = message;
	others["signature"] = asked.decision(asked.partner, shown, "accept")["signature"];
	CHECK(refused(others));
	CHECK(asked.changes.take(asked.owner, message)["type"] == "committed");
}

TEST_CASE("a key that anybody can sign for isn't taken") {
	change::Keys keys;
	const std::string zeros(62, '0');
	CHECK(keys.add("anna", "ed25519:01" + zeros));
	CHECK(keys.add("anna", "ed25519:00" + zeros));
	CHECK(keys.add("anna", "ed25519:ec" + std::string(60, 'f') + "7f"));
	CHECK(keys.add("anna", "ed25519:short"));
	const change::SigningKey key({1, 2, 3});
	CHECK_FALSE(keys.add("anna", key.key()));
	CHECK(change::Keys::fromJson(keys.toJson()).toJson() == keys.toJson());
}

TEST_CASE("what an agent may not touch, however it gets there") {
	Asked asked;
	const auto denied = [&](const std::string& address, const json& text) {
		const json answer = asked.propose(asked.assistant, "A small tidy", {{"set", {{address, text}}}});
		CHECK_MESSAGE(answer["type"] == "refused", address, answer.dump(1).substr(0, 600));
		CHECK_MESSAGE(answer.value("kind", "") == "rule", address, answer.dump(1).substr(0, 600));
	};
	Edited edited;
	const auto text = [&](const std::string& area, const std::string& file, const std::string& name,
	                      const std::string& was, const std::string& is) {
		return edited.replace(area, file, name, was, is).text(area, file, name);
	};
	denied("/server/program/menu/rules.lisp/menuIsOpen",
	       text("menu", "rules.lisp", "menuIsOpen", "price photo", "price photo left"));
	// The function a rule calls is the rule
	denied("/server/program/orders/service.lisp/sum-of-lines", "(defn sum-of-lines [order] (:total order))");
	// A role, a rule under another file's roof, the list of checks, and the permissions themselves
	denied("/server/program/people/rules.lisp/owner",
	       text("people", "rules.lisp", "owner", ":role owner", ":role kitchen"));
	denied("/server/program/menu/service.lisp/anyone", "(defrule anyone \"All.\" :who guest :may [read] :on all)");
	Edited checks, permissions, origins;
	denied(
	    "/server/program/index.server.lisp/osteria",
	    checks
	        .replace("", "index.server.lisp", "osteria", ":middleware [kitchenHours atATable", ":middleware [atATable")
	        .text("", "index.server.lisp", "osteria"));
	denied("/server/program/index.server.lisp/osteria",
	       permissions.replace("", "index.server.lisp", "osteria", "\"agent(/rules)\" ", "")
	           .text("", "index.server.lisp", "osteria"));
	denied("/server/program/index.server.lisp/osteria",
	       origins.replace("", "index.server.lisp", "osteria", ":origins [", ":origins [\"https://elsewhere.example\" ")
	           .text("", "index.server.lisp", "osteria"));
	CHECK(asked.changes.history().proposals().empty());
}

TEST_CASE("the permissions are changed by no revision, the owner's neither") {
	Asked asked;
	Edited edited;
	const json text = edited.replace("", "index.server.lisp", "osteria", ":allow [owner]", ":allow [owner guest]")
	                      .text("", "index.server.lisp", "osteria");
	const json answer =
	    asked.propose(asked.owner, "Guests too", {{"set", {{"/server/program/index.server.lisp/osteria", text}}}});
	CHECK(answer["type"] == "refused");
	CHECK(answer["kind"] == "rule");
}

TEST_CASE("a widening is shown to whoever decides, and to whoever makes it") {
	Asked asked;
	Edited edited;
	const json widen = {{"set",
	                     {{"/server/program/menu/rules.lisp/menuIsOpen",
	                       edited.replace("menu", "rules.lisp", "menuIsOpen", "price photo", "price photo left")
	                           .text("menu", "rules.lisp", "menuIsOpen")}}}};
	const json shown = asked.propose(asked.owner, "Guests see what is left", widen);
	REQUIRE_MESSAGE(shown["type"] == "checked", shown.dump(1));
	CHECK(shown["impact"]["access"]["widened"] == true);
	CHECK(shown["impact"]["access"]["more"] == json::array({"A guest may now read dishes: left."}));
	CHECK(shown["asks"].dump().contains("Someone may read or do more than before"));
	CHECK(asked.changes.program()->commit() == asked.first); // shown, not done
	// Sent on without the widening in it, it isn't what was seen
	json quiet = shown;
	quiet["impact"]["access"]["widened"] = false;
	CHECK(asked.land(asked.owner, quiet, widen)["kind"] == "behind");
	CHECK(asked.land(asked.owner, shown, widen)["type"] == "committed");
}

TEST_CASE("who a change is by is the connection's to say") {
	Asked asked;
	const json message = {{"type", "propose"},      {"id", 1},     {"message", "Dearer"}, {"revision", Asked::dearer()},
	                      {"author", "owner/anna"}, {"by", "anna"}};
	const json shown = asked.changes.take(asked.assistant, message);
	REQUIRE(shown["type"] == "proposed");
	CHECK(shown["author"] == "agent/assistant of anna");
	CHECK(asked.changes.take(Room::guest(7), message)["kind"] == "rule");
	const server::Viewer nobody;
	CHECK(asked.changes.take(nobody, message)["kind"] == "signIn");
	CHECK(asked.changes.take(Room::guest(7), {{"type", "review"}, {"proposal", shown["proposal"]}})["kind"] == "rule");
	CHECK(asked.decide(Room::guest(7), shown, "accept")["kind"] == "rule");
}

TEST_CASE("an app that is frozen takes neither a proposal nor a decision") {
	Asked asked;
	const json shown = asked.allergens();
	change::Host host;
	host.frozen = true;
	change::Changes frozen(change::appOf(osteria()->document()), host);
	CHECK(frozen.take(asked.owner, {{"type", "propose"}, {"message", "x"}, {"revision", Asked::dearer()}})["kind"] ==
	      "rule");
	CHECK(frozen.take(asked.owner, asked.decision(asked.owner, shown, "accept"))["kind"] == "rule");
}

TEST_CASE("a revision sets definitions, and nothing else") {
	Asked asked;
	const std::string dishes = "/server/program/menu/models.lisp/dishes";
	for(const json& revision : std::vector<json>{
	        json{{"patch", json::array()}},
	        json{{"set", {{dishes, "(defmodel dishes"}}}, {"run", json::array({{{"set", "x"}}})}},
	        json{{"set", {{"/server/permissions", json::object()}}}},
	        json{{"set", {{"/state/x", 1}}}},
	        json{{"set", {{dishes, "(defmodel dishes"}}}},
	        json{{"set", {{dishes, 7}}}},
	        json{{"set", {{"/clients/../program/x/y", "z"}}}},
	        json{{"set", {{"no address", "z"}}}},
	        json{{"set", {{dishes + "/deeper", "z"}}}},
	        json{{"remove", json::array({"/server/program/menu/models.lisp/nothing"})}},
	        json{{"set", json::object()}},
	        json("text"),
	    }) {
		const json answer = asked.propose(asked.owner, "Something", revision);
		CHECK_MESSAGE(answer["type"] == "refused", revision.dump(), answer.dump().substr(0, 400));
	}
	for(const json& message :
	    std::vector<json>{json(), json("x"), json::array(), json{{"type", 7}}, json{{"type", "decide"}},
	                      json{{"type", "propose"}, {"check", "yes"}}, json{{"type", "propose"}, {"revert", "ffff"}},
	                      json{{"type", "decide"}, {"proposal", 7}}})
		CHECK(asked.changes.take(asked.owner, message)["type"] == "refused");
}

TEST_CASE("a change the records can't follow lands nowhere") {
	Asked asked;
	asked.refuses = true;
	const json shown = asked.propose(asked.owner, "Dearer", Asked::dearer());
	const json answer = asked.land(asked.owner, shown, Asked::dearer());
	CHECK(answer["type"] == "refused");
	CHECK(asked.changes.program()->commit() == asked.first);
	CHECK(asked.changes.history().head().id == asked.first);
	CHECK(asked.changes.decisions().empty());
}
