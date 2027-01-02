/// @file
/// Grants (Grants.hpp, signin/Book.hpp): what a chain refuses, what it still allows, and that no chain ever allows what
/// the grant before it didn't.

#include "Lent.hpp"

#include <affresco/data/Unit.hpp>

#include <algorithm>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace affresco::signin {
namespace {

using server::Change;
using server::Refusal;
using server::RefusalKind;
using server::Request;
using server::Verb;
using server::Viewer;
using server::test::carbonara;
using server::test::done;
using server::test::Lent;
using server::test::refused;
using server::test::the;

/// A watch of a query. @param name It. @return The request.
Request watching(const std::string& name) {
	Request request;
	request.verb = Verb::Watch;
	request.name = name;
	return request;
}

} // namespace

TEST_CASE("grants: nobody hands on what they don't have") {
	Lent at;
	const Viewer guest = at.table(7);
	const auto refuses = [&](const Viewer& who, const json& asked) {
		const auto answer = at.signIn.handOn(at.room.server, who, asked);
		REQUIRE_MESSAGE(std::holds_alternative<Refusal>(answer), asked.dump());
		return std::get<Refusal>(answer);
	};
	CHECK(refuses(guest, {{"to", "a"}, {"roles", {"owner"}}}).at == "roles");
	CHECK(refuses(guest, {{"to", "a"}, {"may", {"setPrice"}}}).at == "may"); // a command of others
	CHECK(refuses(guest, {{"to", "a"}, {"may", {"no-such-command"}}}).at == "may");
	CHECK(refuses(guest, {{"to", "a"}, {"when", "(<= it.nothing 3)"}}).at == "when");
	for(const char* when :
	    {"(run setPrice)", "(<= was.total 3)", "(deleted? it)", "true", "((", "", "(<= it.total 1) 2"})
		CHECK(refuses(guest, {{"to", "a"}, {"when", when}}).kind == RefusalKind::Shape);
	CHECK(refuses(guest, {{"to", "a"}, {"until", *at.room.clock - 1}}).kind == RefusalKind::Shape);
	CHECK(refuses(guest, {{"to", ""}}).kind == RefusalKind::Shape);
	CHECK(refuses(guest, json::object()).kind == RefusalKind::Shape);
	CHECK(refuses(guest, {{"to", "a"}, {"id", "table-8"}}).kind == RefusalKind::Shape); // nor who it signs in
	CHECK(refuses(guest, {{"to", "a"}, {"names", {{"table", 8}}}}).kind == RefusalKind::Shape);
	Viewer nobody = guest;
	nobody.grant = "0123456789abcdef";
	CHECK(refuses(nobody, {{"to", "a"}}).kind == RefusalKind::SignIn);
	CHECK(refuses({}, {{"to", "a"}}).kind == RefusalKind::SignIn);

	// Someone who got part of it hands on no more than that part
	const Viewer part =
	    at.handed(guest, {{"to", "a"}, {"may", {"read", "placeOrder"}}, {"until", *at.room.clock + 1000}, {"runs", 3}});
	CHECK(refuses(part, {{"to", "b"}, {"may", {"cancelLine"}}}).at == "may");
	CHECK(refuses(part, {{"to", "b"}, {"until", *at.room.clock + 2000}}).at == "until");
	CHECK(refuses(part, {{"to", "b"}, {"runs", 4}}).at == "runs");
}

TEST_CASE("grants: an agent does what its grant says, and nothing else its person could") {
	Lent at;
	const Viewer owner = at.owner();
	const Viewer agent =
	    at.handed(owner, {{"to", "agent/assistant"}, {"may", {"read", "setPrice"}}, {"when", "(<= it.price 1000)"}});
	CHECK(agent.id == "ana");
	CHECK(agent.agent == "assistant");
	(void)done(at.room.run(agent, "setPrice", {{"dish", "dish_tiramisu"}, {"price", 800}}));
	CHECK(refused(at.room.run(agent, "endDay")).kind == RefusalKind::Missing);
	CHECK(refused(at.room.run(agent, "markSoldOut", {{"dish", "dish_tiramisu"}})).kind == RefusalKind::Missing);
	// Neither on a record its condition leaves out, nor to a value that would leave it out
	CHECK(refused(at.room.run(agent, "setPrice", {{"dish", "dish_carbonara"}, {"price", 900}})).kind !=
	      RefusalKind::Failed);
	CHECK(refused(at.room.run(agent, "setPrice", {{"dish", "dish_tiramisu"}, {"price", 1001}})).kind ==
	      RefusalKind::Rule);
	CHECK(the(at.room.store.get("dishes", "dish_carbonara")).fields["price"] == 1400);
	CHECK(the(at.room.store.get("dishes", "dish_tiramisu")).fields["price"] == 800);
	const json menu = done(at.room.read(agent, "menu")).value;
	REQUIRE(menu.size() == 1); // it isn't told of the others
	CHECK(menu[0]["name"] == "Tiramisu");
	Request node;
	node.node = "dish_carbonara";
	CHECK(refused(at.room.server.call(agent, node)).kind == RefusalKind::Missing);
	// Without `read`, nothing at all is read
	const Viewer blind = at.handed(owner, {{"to", "printer"}, {"may", {"setPrice"}}});
	const auto answer = at.room.read(blind, "menu");
	CHECK((std::holds_alternative<Refusal>(answer) || std::get<server::Result>(answer).value.empty()));
}

TEST_CASE("grants: a role that is left out is gone, and so are its checks") {
	Lent at;
	at.room.give("staff", {{"id", "s2"}, {"person", "leo"}, {"name", "Leo"}, {"role", "kitchen"}});
	const Viewer leo = at.in("token", at.signIn.give({.way = "token", .id = "leo"}));
	CHECK(leo.roles == std::vector<std::string>{"kitchen"});
	const Viewer handed = at.handed(leo, {{"to", "tablet"}, {"roles", {"kitchen"}}});
	CHECK(at.room.server.asNow(handed).roles == std::vector<std::string>{"kitchen"});
	// The record that gave the role is gone: at the next call, so is the role, whatever was handed on
	at.room.store.remove("staff", "s2", "test");
	at.room.server.wrote({"staff"});
	CHECK(at.room.server.asNow(handed).roles.empty());
	CHECK(std::holds_alternative<Refusal>(at.room.read(handed, "kitchenBoard")));
	CHECK(std::holds_alternative<Refusal>(at.room.read(leo, "kitchenBoard")));
	// A viewer who says it has a role that its grant doesn't give, doesn't have it
	Viewer liar = at.table(7);
	liar.roles = {"owner"};
	CHECK(refused(at.room.run(liar, "endDay")).kind == RefusalKind::SignIn);
}

TEST_CASE("grants: a count is a count, whoever spends it") {
	Lent at;
	const Viewer guest = at.table(7);
	const Viewer friendOf = at.handed(guest, {{"to", "friend"}, {"runs", 2}});
	const Viewer second = at.handed(friendOf, {{"to", "friend/2"}});
	(void)done(at.room.run(friendOf, "placeOrder", carbonara(1)));
	CHECK(refused(at.room.run(second, "placeOrder", carbonara(20))).kind == RefusalKind::Rule); // it wrote nothing
	(void)done(at.room.run(second, "placeOrder", carbonara(1), "k1"));
	CHECK(done(at.room.run(second, "placeOrder", carbonara(1), "k1")).again); // the same run, answered again
	const Refusal none = refused(at.room.run(second, "placeOrder", carbonara(1)));
	CHECK(none.message.contains("no runs left"));
	CHECK(refused(at.room.run(friendOf, "placeOrder", carbonara(1))).message == none.message);
	(void)done(at.room.run(guest, "placeOrder", carbonara(1))); // whose own never was counted
	CHECK(at.signIn.handedOn(guest)[0]["used"] == 2);
}

TEST_CASE("grants: eight deep and no deeper, taken back from the middle") {
	Lent at;
	std::vector<Viewer> chain = {at.table(7)};
	for(int i = 1; i < 8; ++i) chain.push_back(at.handed(chain.back(), {{"to", "hand-" + std::to_string(i)}}));
	const auto ninth = at.signIn.handOn(at.room.server, chain.back(), {{"to", "one-more"}});
	REQUIRE(std::holds_alternative<Refusal>(ninth));
	(void)done(at.room.run(chain.back(), "placeOrder", carbonara(1)));
	// Nobody takes back what isn't from theirs: not their own, nor their giver's, nor another table's
	CHECK_FALSE(at.signIn.takeBack(chain[3], chain[3].grant));
	CHECK_FALSE(at.signIn.takeBack(chain[3], chain[2].grant));
	CHECK_FALSE(at.signIn.takeBack(at.table(8), chain[3].grant));
	CHECK(at.signIn.handedOn(chain[3]).size() == 4);
	CHECK(at.signIn.takeBack(chain[1], chain[4].grant));
	for(std::size_t i = 0; i < chain.size(); ++i)
		CHECK(std::holds_alternative<Refusal>(at.room.read(chain[i], "menu")) == (i >= 4));
	CHECK_FALSE(at.signIn.takeBack(chain[1], chain[4].grant)); // it is gone
}

TEST_CASE("grants: a watch ends the moment its grant does, before it is told anything more") {
	Lent at;
	const Viewer owner = at.owner();
	const Viewer agent = at.handed(owner, {{"to", "agent/assistant"}, {"until", *at.room.clock + 5000}});
	const Viewer other = at.handed(owner, {{"to", "agent/other"}});
	std::vector<Change> owners;
	std::vector<Change> agents;
	std::vector<Change> others;
	std::uint64_t id = 0;
	const auto watches = [&](const Viewer& who, const std::string& what, std::vector<Change>& told) {
		(void)done(
		    at.room.server.watch(who, watching(what), who.agent, [&](const Change& c) { told.push_back(c); }, id));
	};
	for(const char* what : {"menu", "orderPlaced"}) {
		watches(owner, what, owners);
		watches(agent, what, agents);
		watches(other, what, others);
	}
	// Taken back: the topic's event and the menu's change reach the owner and the other agent alone
	CHECK(at.signIn.takeBack(owner, other.grant));
	at.room.server.tell("orderPlaced", {{"order", "order_1"}, {"table", 7}});
	REQUIRE(others.size() == 2);
	for(const Change& change : others) {
		CHECK(the(change.ended).kind == RefusalKind::SignIn);
	}
	CHECK(owners.size() == 1);
	CHECK(agents.size() == 1);
	// Over: with nothing written either, and once
	*at.room.clock += 5000;
	at.room.server.endGrants();
	at.room.server.endGrants();
	REQUIRE(agents.size() == 3);
	CHECK(agents[1].ended);
	CHECK(agents[2].ended);
	(void)done(at.room.run(owner, "setPrice", {{"dish", "dish_tiramisu"}, {"price", 800}}));
	CHECK(owners.size() == 2);
	CHECK(agents.size() == 3);
	CHECK(others.size() == 2);
}

TEST_CASE("grants: each grant of one person has its own keys, and a grant shown again has the same") {
	Lent at;
	const std::string code = at.signIn.give({.way = "code", .id = "table-7", .names = {{"table", 7}}});
	const Viewer phone = at.in("code", code);
	const server::Result ran = done(at.room.run(phone, "placeOrder", carbonara(1), "same-key"));
	CHECK(done(at.room.run(at.in("code", code), "placeOrder", carbonara(1), "same-key")).again);
	// As `grant` gives another to somebody's agent, or to somebody for less: what the first was answered isn't told
	const Viewer agent =
	    at.in("code", at.signIn.give({.way = "code", .id = "table-7", .names = {{"table", 7}}, .to = "agent/bot"}));
	CHECK(agent.agent == "bot");
	CHECK_FALSE(done(at.room.run(agent, "placeOrder", carbonara(1), "same-key")).again);
	const Viewer second = at.table(7);
	const server::Result other = done(at.room.run(second, "placeOrder", carbonara(1), "same-key"));
	CHECK_FALSE(other.again);
	CHECK(other.undo != ran.undo);
}

TEST_CASE("grants: two holders of one table keep their keys and their undo apart, and the journal says who") {
	Lent at;
	const Viewer guest = at.table(7);
	const Viewer one = at.handed(guest, {{"to", "agent/one"}});
	const Viewer two = at.handed(guest, {{"to", "agent/two"}});
	(void)done(at.room.run(two, "placeOrder", carbonara(1), "same-key"));
	const server::Result ran = done(at.room.run(one, "placeOrder", carbonara(1), "same-key"));
	CHECK_FALSE(ran.again);
	CHECK(std::holds_alternative<Refusal>(at.room.server.undo(two, ran.undo, "u1")));
	CHECK(std::holds_alternative<Refusal>(at.room.server.undo(at.table(8), ran.undo, "u2")));
	(void)done(at.room.server.undo(one, ran.undo, "u3"));
	const std::vector<data::RunNote> runs = data::runs(at.room.store, 10);
	const auto undone = std::ranges::find_if(runs, [](const data::RunNote& run) { return run.key.contains("u3"); });
	REQUIRE(undone != runs.end());
	const json chain = undone->chain;
	REQUIRE(chain.size() == 2);
	CHECK(chain[0]["to"] == "table-7");
	CHECK(chain[1]["to"] == "agent/one");
	CHECK(chain[1]["by"] == "table-7");
	CHECK(chain[1]["grant"] == one.grant);
}

TEST_CASE("grants: what was changed where it is kept, moved to another chain or signed elsewhere lets nobody in") {
	Lent at;
	const Viewer guest = at.table(7);
	const Viewer narrow = at.handed(guest, {{"to", "friend"}, {"may", {"read"}}});
	const Grant kept = the(at.vault->grant(narrow.grant));
	const auto stands = [&](const Grant& changed) {
		(void)at.vault->takeBack(kept.secret.place);
		at.vault->keep(changed);
		return Book(at.vault).standing(narrow.grant, *at.room.clock) != nullptr;
	};
	CHECK(stands(kept));
	Grant changed = kept;
	changed.may.reset();
	CHECK_FALSE(stands(changed));
	changed = kept;
	changed.id = "table-8";
	CHECK_FALSE(stands(changed));
	changed.signature = signatureOf(changed, the(at.vault->grant(guest.grant)).signature, at.vault->key());
	CHECK_FALSE(stands(changed)); // even signed: it isn't part of the one before it
	changed = kept;
	changed.parent = "";
	CHECK_FALSE(stands(changed));
	changed = kept;
	changed.parent = at.table(8).grant;
	CHECK_FALSE(stands(changed));
	changed = kept;
	changed.signature = signatureOf(kept, the(at.vault->grant(guest.grant)).signature, "another server's key");
	CHECK_FALSE(stands(changed));
	changed = kept;
	changed.parent = narrow.grant; // a ring
	CHECK_FALSE(stands(changed));
}

TEST_CASE("grants: a condition on a field the program lost lets nothing through") {
	Lent at;
	const Viewer agent = at.handed(at.owner(), {{"to", "agent/assistant"}, {"when", "(<= it.seats 4)"}});
	CHECK(done(at.room.read(agent, "menu")).value.size() == 2); // it is about the tables alone
	json document = server::readServer(std::string(AFFRESCOUI_EXAMPLES) + "/osteria/server/index.server.lisp");
	auto& tables = document["program"]["orders"]["models.lisp"]["tables"].get_ref<std::string&>();
	const std::string field = ":seats (integer :minimum 1 :default 2)";
	REQUIRE(tables.contains(field));
	tables.replace(tables.find(field), field.size(), "");
	at.room.server.use(std::make_shared<const server::Program>(document, "c2"));
	CHECK(refused(at.room.read(agent, "menu")).kind == RefusalKind::SignIn);
}

TEST_CASE("grants: a grant is read from the form a person writes, and from nothing else") {
	const json read = server::readGrantForm(
	    R"((grant "Prices of the desserts." :to agent/assistant :may [read setPrice] :when (<= it.price 1000) :runs 10))");
	CHECK(read["to"] == "agent/assistant");
	CHECK(read["may"] == json({"read", "setPrice"}));
	const Grant grant = askedFor(read);
	CHECK(grant.when == "(<= it.price 1000)");
	CHECK(grant.runs == 10);
	for(const char* wrong : {"", "(grant)", "(grant :to a)", "(revoke \"x\" :to a)", R"((grant "x" :to a :id "b"))",
	                         R"((grant "x" :to a) (grant "y" :to b))", "(grant \"x\" :to a", "(grant \"x\" :to)"})
		CHECK_THROWS_AS((void)server::readGrantForm(wrong), DocumentError);
	for(const json& wrong : {json{{"to", "a"}, {"runs", -1}}, json{{"to", "a"}, {"runs", 1.5}}, json{{"to", "../x y"}},
	                         json{{"to", "a"}, {"may", "read"}}, json{{"to", "a"}, {"parent", "x"}},
	                         json{{"to", "a"}, {"until", "tomorrow"}}, json::array({1}), json(nullptr)})
		CHECK_THROWS_AS((void)askedFor(wrong), DocumentError);
}

} // namespace affresco::signin
