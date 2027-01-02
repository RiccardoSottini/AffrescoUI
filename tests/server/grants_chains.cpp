/// @file
/// The property that grants stand on: whatever a chain is made of, no grant in it allows what the one before it didn't.
/// The chains are generated from a seed; what each of their grants allows is found by trying everything there is to
/// try.

#include "Lent.hpp"

#include <algorithm>
#include <array>
#include <random>
#include <set>
#include <string>
#include <variant>
#include <vector>

namespace affresco::signin {
namespace {

using server::Answer;
using server::Refusal;
using server::Request;
using server::Result;
using server::Verb;
using server::Viewer;
using server::test::carbonara;
using server::test::Lent;
using server::test::the;

/// A server with something of every kind to read and to change.
struct Tried : Lent {
	Tried() {
		room.give("staff", {{"id", "s2"}, {"person", "leo"}, {"name", "Leo"}, {"role", "kitchen"}});
		for(const int table : {7, 8}) {
			const std::string id = std::to_string(table);
			room.give("orders", {{"id", "order_" + id},
			                     {"table", table},
			                     {"total", table == 7 ? 1400 : 700},
			                     {"placedAt", server::test::evening}});
			room.give("lines", {{"id", "line_" + id},
			                    {"order", "order_" + id},
			                    {"dish", table == 7 ? "dish_carbonara" : "dish_tiramisu"},
			                    {"count", 1},
			                    {"price", table == 7 ? 1400 : 700},
			                    {"placedAt", server::test::evening}});
		}
	}
	/// Whether something is let through; what it wrote is taken away again. @param who Who tries.
	/// @param command The command. @param with Its arguments. @return Whether.
	bool runs(const Viewer& who, const std::string& command, const json& with) {
		Request request;
		request.verb = Verb::Run;
		request.name = command;
		request.with = with;
		if(std::holds_alternative<Refusal>(room.server.call(who, request))) return false;
		(void)room.store.undo();
		return true;
	}
	/// Everything a viewer may do and see. @param who Who. @return A line for each thing.
	std::set<std::string> all(const Viewer& who) {
		std::set<std::string> found;
		for(const char* query : {"menu", "tableOrder", "kitchenBoard", "tonight"})
			if(const Answer answer = room.read(who, query); std::holds_alternative<Result>(answer))
				seen(query, std::get<Result>(answer).value, found);
		for(const char* node :
		    {"dish_carbonara", "dish_tiramisu", "dish_secret", "order_7", "order_8", "line_7", "line_8", "s1", "s2"}) {
			Request request;
			request.node = node;
			if(const Answer answer = room.server.call(who, request); std::holds_alternative<Result>(answer))
				for(const auto& [field, value] : std::get<Result>(answer).value.items())
					found.insert("node " + std::string(node) + " " + field);
		}
		for(const char* topic : {"orderPlaced", "lineReady", "dishSoldOut"}) {
			Request request;
			request.verb = Verb::Watch;
			request.name = topic;
			std::uint64_t id = 0;
			if(std::holds_alternative<Result>(
			       room.server.watch(who, request, "tried", [](const server::Change&) {}, id)))
				found.insert("hears " + std::string(topic));
		}
		room.server.leave("tried");
		done(who, found);
		return found;
	}

private:
	/// Adds what a viewer may do. @param who Who. @param found Gets a line for each.
	void done(const Viewer& who, std::set<std::string>& found) {
		for(const char* dish : {"dish_carbonara", "dish_tiramisu"}) {
			for(const int price : {500, 1200})
				if(runs(who, "setPrice", {{"dish", dish}, {"price", price}}))
					found.insert("prices " + std::string(dish) + " " + std::to_string(price));
			if(runs(who, "markSoldOut", {{"dish", dish}})) found.insert("sells out " + std::string(dish));
		}
		for(const char* line : {"line_7", "line_8"}) {
			if(runs(who, "moveLine", {{"line", line}})) found.insert("moves " + std::string(line));
			if(runs(who, "cancelLine", {{"line", line}})) found.insert("cancels " + std::string(line));
		}
		if(runs(who, "placeOrder", carbonara(1))) found.insert("orders");
	}
	/// Adds what an answer shows. @param query The query. @param value The answer. @param found Gets it.
	static void seen(const std::string& query, const json& value, std::set<std::string>& found) {
		if(!value.is_array()) {
			if(!value.is_null()) found.insert(query + " is answered");
			return;
		}
		for(const json& record : value)
			for(const auto& [field, what] : record.items())
				found.insert(std::string(query).append(" ").append(record.value("id", "?")).append(" ").append(field));
	}
};

/// Makes grants out of nothing but a seed.
class Maker {
public:
	/// Starts. @param seed The seed.
	explicit Maker(unsigned seed) : random_(seed) {}
	/// Some of a list. @param all The list. @return They, in its order.
	template <std::size_t N> std::vector<std::string> some(const std::array<const char*, N>& all) {
		std::vector<std::string> made;
		for(const char* one : all)
			if(below(2) == 0) made.emplace_back(one);
		return made;
	}
	/// A number. @param most One more than the largest. @return It.
	std::size_t below(std::size_t most) { return random_() % most; } // the same everywhere, unlike a distribution
	/// What somebody might ask to hand on, allowed or not. @param now The time. @return It.
	json asked(std::int64_t now) {
		constexpr std::array roles = {"guest", "kitchen", "owner"};
		constexpr std::array actions = {"read",       "setPrice",   "markSoldOut", "moveLine",
		                                "cancelLine", "placeOrder", "endDay",      "noSuchThing"};
		constexpr std::array conditions = {"(<= it.price 1000)",        "(= it.table 7)",
		                                   "(= it.table viewer.table)", "(not it.hidden)",
		                                   "(not= it.state \"open\")",  "(or (= it.course \"main\") (> it.price 5000))",
		                                   "(= it.order.table 8)",      "(>= it.total 1000)"};
		json made = {{"to", "hand/" + std::to_string(below(1000))}};
		if(below(4) == 0)
			if(const auto named = some(roles); !named.empty()) made["roles"] = named;
		if(below(2) == 0) {
			std::vector<std::string> named = some(actions);
			if(named.empty()) named = {"read"};
			made["may"] = named;
		}
		if(below(2) == 0) made["when"] = conditions[below(conditions.size())];
		if(below(4) == 0) made["until"] = now + static_cast<std::int64_t>(below(3)) * 1000;
		return made;
	}

private:
	std::mt19937 random_; ///< The same numbers on every machine.
};

/// The next grant of a chain, kept without anybody asking whether it is the giver's to give: what somebody who could
/// write to the vault with the server's key would make. @param at The server. @param from The giver's grant.
/// @param asked What. @return Its holder.
Viewer forced(Lent& at, const Viewer& from, const json& asked) {
	Grant made = askedFor(asked);
	if(!made.when.empty()) {
		const auto on = server::modelsOf(at.room.server.program(), server::readCondition(made.when));
		made.on.assign(on.begin(), on.end());
	}
	const Grant before = the(at.vault->grant(from.grant));
	made.way = before.way;
	made.id = before.id;
	made.names = before.names;
	made.parent = from.grant;
	made.secret = kept("secret " + from.grant + asked.dump());
	Viewer holder = from;
	holder.grant = made.secret.place;
	Book(at.vault).keep(std::move(made), *at.room.clock);
	return holder;
}

} // namespace

TEST_CASE("grants: no chain ever allows what the one before it didn't") {
	Tried at;
	const std::array<Viewer, 3> roots = {at.owner(), at.table(7),
	                                     at.in("token", at.signIn.give({.way = "token", .id = "leo"}))};
	REQUIRE(at.all(roots[0]).size() > 30); // there is something to lose
	REQUIRE(at.all(roots[1]).contains("orders"));
	std::size_t narrowed = 0;
	std::size_t refusedToHandOn = 0;
	for(unsigned seed = 1; seed <= 400; ++seed) {
		Maker maker(seed);
		Viewer last = roots[maker.below(roots.size())];
		std::set<std::string> had = at.all(last);
		for(std::size_t depth = 2; depth <= server::maxGrants && !had.empty(); ++depth) {
			const json asked = maker.asked(*at.room.clock);
			const auto given = at.signIn.handOn(at.room.server, last, asked);
			if(std::holds_alternative<Refusal>(given)) ++refusedToHandOn;
			const Viewer next = std::holds_alternative<Refusal>(given)
			                        ? forced(at, last, asked) // and if it were there all the same?
			                        : at.in(last.way, std::get<HandedOn>(given).secret);
			std::set<std::string> has = at.all(next);
			INFO("seed ", seed, ", depth ", depth, ": ", asked.dump());
			for(const std::string& one : has) CHECK_MESSAGE(had.contains(one), one);
			narrowed += has.size() < had.size() ? 1U : 0U;
			had = std::move(has);
			last = next;
		}
	}
	CHECK(narrowed > 100);
	CHECK(refusedToHandOn > 20);
}

} // namespace affresco::signin
