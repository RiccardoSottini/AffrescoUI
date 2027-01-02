/// @file
/// A model's `:private` fields: whatever way an agent comes in by, nothing that runs for it reads them, and it finds,
/// orders and counts nothing by them. A person with the same role reads them.

#include "Agent.hpp"
#include "Changed.hpp"
#include "Served.hpp"

#include <affresco/contract/Contract.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace affresco::serving {

namespace {

using server::Answer;
using server::Refusal;
using server::RefusalKind;
using server::Request;
using server::Result;
using server::Viewer;
using test::call;
using test::HttpClient;
using test::Someone;

/// Osteria, whose staff have a number to open the till with, and shifts that only name who has them in private. What is
/// asked of them is code, in every shape a record can be given back in.
/// @return The source.
server::test::Edited till() {
	server::test::Edited made;
	made.replace("people", "models.lisp", "staff", ":name (string",
	             ":pin (integer :private true)\n           :name (string");
	made.replace("people", "models.lisp", "staff", "[kitchen owner] :required true)}",
	             "[kitchen owner] :required true)}\n  :has {:shifts (many :of shifts :by member)}");
	const auto put = [&](const std::string& name, const std::string& is) {
		made.put("people", "models.lisp", name, is);
	};
	put("shifts", R"((defmodel shifts "Who works when." :one shift :version 1
	  :fields {:member (reference :to staff :required true :private true) :day (string :maxLength 10)}))");
	put("staffList", R"((defquery staffList "The staff." :for [owner] :from staff))");
	put("staffWithShifts", R"((defquery staffWithShifts "The staff and when they work." :for [owner]
	  :from staff :pull [person pin {:shifts [day]}]))");
	put("byPin", R"((defquery byPin "The staff by number." :for [owner] :from staff :sort [pin]))");
	put("withPin", R"((defquery withPin "Whose number it is." :for [owner]
	  :arguments {:pin {:type (integer) :description "The number."}} :from staff :where {:pin ~pin} :pull [person]))");
	put("shiftsOfPin", R"((defquery shiftsOfPin "When whoever has a number works." :for [owner]
	  :from shifts :where {:any [{:day "never"} {:member.pin 330033033}]}))");
	put("oneOfThem",
	    R"((defquery oneOfThem "One of the staff, by code." :for [owner] [] (record "staff" "staff_ada")))");
	put("renamed", R"((defquery renamed "The same under other names, by code." :for [owner] []
	  {:first (let [ada (record "staff" "staff_ada")] {:code (:pin ada) :all (vals ada)})
	   :list (map (fn [one] [(:person one) (:pin one)]) data.staffList)
	   :shifts (:shifts (record "staff" "staff_ada"))}))");
	put("counted", R"((defquery counted "How many have a number, by code." :for [owner] []
	  (count (filter (fn [one] (= (:pin one) 330033033)) data.staffList))))");
	put("throughPin", R"((defquery throughPin "The first by number, by code." :for [owner] [] (first data.byPin)))");
	put("givePin", R"((defcommand givePin "Gives a number to open the till with."
	  :arguments {:pin {:type (integer :required true) :description "The number."}} :returns member
	  [pin] (update-record "staff" :id "staff_ada" :fields {:pin pin})))");
	put("repeatPin", R"((defcommand repeatPin "Writes a number down where everybody reads it."
	  :returns shift
	  [] (let [ada (update-record "staff" :id "staff_ada" :fields {:role "kitchen"})]
	       (insert "shifts" :fields {:member "staff_ada" :day (str (:pin ada))}))))");
	put("ownPin", R"((defroute ownPin "One of the staff." :for [owner] :get "/own/pin"
	  [request] {:status 200 :body (record "staff" "staff_ada")}))");
	put("ownPinAs", R"((defroute ownPinAs "One of the staff, as the owner." :for [owner] :get "/own/pin-as" :as owner
	  [request] {:status 200 :body {:code (:pin (record "staff" "staff_ada")) :all (vals (record "staff" "staff_ada"))}}))");
	return made;
}

/// The staff. @return They: Ada's number is 330033033 and Leo's 770077077.
json staff() {
	return json::array(
	    {{{"id", "staff_ada"}, {"person", "ada"}, {"name", "ADAS NAME"}, {"role", "kitchen"}, {"pin", 330033033}},
		 {{"id", "staff_leo"}, {"person", "leo"}, {"name", "LEOS NAME"}, {"role", "owner"}, {"pin", 770077077}}});
}

/// Whether a text tells anything private. @param text It. @return true if so.
bool tells(const std::string& text) {
	return text.contains("330033033") || text.contains("770077077") || text.contains("ADAS") || text.contains("LEOS") ||
	       text.contains("440044044");
}
/// The same of an answer. @param answer It. @return true if so.
bool tells(const Answer& answer) {
	const auto* refusal = std::get_if<Refusal>(&answer);
	return tells(refusal ? refusal->toJson().dump() : std::get<Result>(answer).value.dump());
}

/// Who answers what people ask: it looks at all there is, and keeps what it was told.
class Looking final : public ask::Model {
public:
	/// Looks, or ends. @param prompt What was said. @return What it says.
	ask::Spoken answer(const ask::Prompt& prompt) override {
		heard.clear();
		for(const ask::Said& said : prompt.said)
			if(said.by != ask::Said::By::Model) heard += said.text + "\n";
		static constexpr std::array looks = {"staffList", "renamed", "oneOfThem"};
		if(asked < looks.size()) return {.text = json{{"look", "read"}, {"query", looks.at(asked++)}}.dump()};
		return {.text = R"({"kind":"words","message":"That is all."})"};
	}
	std::size_t asked = 0; ///< How often it looked.
	std::string heard;     ///< What it was told by the last time it spoke.
};

/// A room with the staff and their numbers.
struct Till {
	Till() : room(till().program()) {
		const json all = staff();
		for(const json& one : all) room.give("staff", one);
		room.give("shifts", {{"id", "shift_1"}, {"member", "staff_ada"}, {"day", "monday"}});
		agent.agent = "bot";
	}
	/// A query's answer. @param who Who asks. @param query It. @param with Its arguments. @param pull What to take.
	/// @return The answer.
	Answer read(const Viewer& who, const std::string& query, const json& with = json::object(),
	            const json& pull = nullptr) {
		return room.read(who, query, with, pull);
	}
	server::test::Room room;                           ///< The server.
	Viewer owner = server::test::Room::staff("owner"); ///< A person.
	Viewer agent = server::test::Room::staff("owner"); ///< Their agent.
};

/// Osteria with its private fields, served, and two who come to it with a token: a person and an agent of theirs.
struct Served {
	Served() {
		ServerApp app = readApp(std::string(AFFRESCOUI_EXAMPLES) + "/osteria");
		app.program = till().program();
		Options options;
		options.infrastructure = laptop(folder.path, *app.program);
		options.infrastructure.listen = "127.0.0.1:0";
		options.infrastructure.model = answers;
		options.lines = false;
		options.given = {{"staff", staff()}};
		serving = std::make_unique<Serving>(app, std::move(options), usualParts());
		person = serving->signIn().give({.way = "token", .id = "leo"});
		signin::Grant given{.way = "token", .id = "leo"};
		given.to = "agent/bot";
		agent = serving->signIn().give(given);
		client = std::make_unique<HttpClient>(serving->port());
	}
	/// Reads a path. @param path The path. @param token Whose token. @return The whole answer.
	[[nodiscard]] std::string get(const std::string& path, const std::string& token) const {
		return client->ask("GET", path, "Authorization: Bearer " + token + "\r\n");
	}
	/// Sends a body. @param path Where. @param token Whose token. @param body It. @param more Other headers, each with
	/// its line end. @return The whole answer.
	[[nodiscard]] std::string post(const std::string& path, const std::string& token, const json& body,
	                               const std::string& more = {}) const {
		return client->ask("POST", path,
		                   "Content-Type: application/json\r\n" + more + "Authorization: Bearer " + token + "\r\n",
		                   body.dump());
	}

	test::Folder folder;                                            ///< Where it keeps its records.
	std::shared_ptr<Looking> answers = std::make_shared<Looking>(); ///< What answers in words.
	std::unique_ptr<Serving> serving;                               ///< The server.
	std::string person;                                             ///< The person's token.
	std::string agent;                                              ///< The agent's.
	std::unique_ptr<HttpClient> client;                             ///< A client of it.
};

} // namespace

TEST_CASE("private fields: no shape a program gives its records in has one for an agent") {
	Till till;
	for(const char* query : {"staffList", "staffWithShifts", "oneOfThem", "renamed"}) {
		CHECK_MESSAGE(tells(till.read(till.owner, query)), query);
		CHECK_MESSAGE(!tells(till.read(till.agent, query)), query);
	}
	const Result list = server::test::done(till.read(till.agent, "staffList"));
	CHECK(list.value.size() == 2); // the records are there: it is a field they don't have
	CHECK(list.value[0]["person"] == "ada");
	const json all = {{"model", "staff"}};
	CHECK(tells(till.read(till.owner, "records", all)));
	CHECK_FALSE(tells(till.read(till.agent, "records", all)));
	// Nor does it take one by its name
	CHECK(server::test::refused(till.read(till.agent, "staffList", json::object(), {"pin"})).kind ==
	      RefusalKind::Missing);
	Request node;
	node.node = "staff_ada";
	CHECK(tells(till.room.server.call(till.owner, node)));
	CHECK_FALSE(tells(till.room.server.call(till.agent, node)));
}

TEST_CASE("private fields: an agent finds, orders and counts nothing by one") {
	Till till;
	const json three = {{"pin", 330033033}};
	CHECK(server::test::done(till.read(till.owner, "withPin", three)).value.size() == 1);
	CHECK(server::test::done(till.read(till.owner, "shiftsOfPin")).value.size() == 1);
	CHECK(server::test::done(till.read(till.owner, "counted")).value == 1);
	for(const char* query : {"withPin", "byPin", "shiftsOfPin"})
		CHECK_MESSAGE(server::test::refused(till.read(till.agent, query)).kind == RefusalKind::Missing, query);
	CHECK(server::test::refused(till.read(till.agent, "withPin", three)).kind == RefusalKind::Missing);
	CHECK(server::test::refused(till.read(till.agent, "throughPin")).kind == RefusalKind::Rule);
	CHECK(server::test::done(till.read(till.agent, "counted")).value == 0);
}

TEST_CASE("private fields: a reference that is one leads an agent neither there nor back") {
	Till till;
	const json shifts = json::array({json{{"shifts", json::array({"day"})}}});
	CHECK(server::test::done(till.read(till.owner, "staffWithShifts")).value.dump().contains("monday"));
	CHECK_FALSE(server::test::done(till.read(till.agent, "staffWithShifts")).value.dump().contains("monday"));
	CHECK_FALSE(server::test::done(till.read(till.agent, "renamed")).value.dump().contains("monday"));
	CHECK(server::test::refused(till.read(till.agent, "staffWithShifts", json::object(), shifts)).kind ==
	      RefusalKind::Missing);
	CHECK_FALSE(
	    server::test::done(till.read(till.agent, "records", {{"model", "shifts"}})).value.dump().contains("ada"));
}

TEST_CASE("private fields: what a command gives an agent has none, nor does it write one down elsewhere") {
	Till till;
	CHECK_FALSE(tells(till.room.run(till.agent, "givePin", {{"pin", 440044044}}, "a")));
	CHECK(server::test::done(till.read(till.owner, "staffList")).value.dump().contains("440044044")); // it was written
	(void)server::test::done(till.room.run(till.agent, "repeatPin"));
	CHECK_FALSE(tells(till.read(till.owner, "records", {{"model", "shifts"}})));
	(void)server::test::done(till.room.run(till.owner, "repeatPin"));
	CHECK(tells(till.read(till.owner, "records", {{"model", "shifts"}}))); // what a person's run writes, it writes
}

TEST_CASE("private fields: the key of somebody's run gives their agent nothing of its answer") {
	Till till;
	CHECK(tells(till.room.run(till.owner, "givePin", {{"pin", 330033033}}, "the key")));
	const Result again = server::test::done(till.room.run(till.agent, "givePin", {{"pin", 330033033}}, "the key"));
	CHECK_FALSE(tells(again.value.dump()));
	CHECK(server::test::done(till.room.run(till.agent, "givePin", {{"pin", 330033033}}, "the key")).again); // its own
}

TEST_CASE("private fields: who watches through an agent shares no answer with a person, and is told none") {
	Till till;
	std::vector<std::string> told;
	std::uint64_t id = 0;
	for(const char* query : {"staffList", "oneOfThem", "renamed"}) {
		Request request;
		request.verb = server::Verb::Watch;
		request.name = query;
		const auto nothing = [](const server::Change&) {};
		CHECK(tells(till.room.server.watch(till.owner, request, "one", nothing, id)));
		CHECK_FALSE(tells(till.room.server.watch(
		    till.agent, request, "two", [&](const server::Change& change) { told.push_back(change.patch.dump()); },
		    id)));
	}
	(void)server::test::done(till.room.run(till.owner, "givePin", {{"pin", 440044044}}));
	(void)server::test::done(till.room.run(till.owner, "repeatPin"));
	CHECK_FALSE(tells(json(told).dump()));
}

TEST_CASE("private fields: an agent's contract has neither them nor the queries that go by one") {
	const auto program = till().program();
	const contract::Contract person = contract::contractOf(*program, "owner");
	const contract::Contract agent = contract::contractOf(*program, "owner", true);
	CHECK(person.query("byPin"));
	CHECK(contract::write(person).contains("pin"));
	for(const char* query : {"byPin", "withPin", "shiftsOfPin"}) CHECK_FALSE(agent.query(query));
	CHECK(agent.query("staffList"));
	const json fields = contract::toJson(agent)["models"]["staff"]["fields"];
	CHECK_FALSE(fields.contains("pin"));
	CHECK_FALSE(fields.contains("name"));
	CHECK(fields.contains("person"));
	CHECK_FALSE(contract::toJson(agent)["models"]["staff"].contains("has"));
}

TEST_CASE("private fields: a rule is worked out on the whole record, for an agent too") {
	server::test::Edited source = till();
	source.put("people", "rules.lisp", "nobodyHasNone",
	           R"((defrule nobodyHasNone "A number is never one that is known to all."
	             :never (let [now (:pin it)] (= now 1234)) :on staff))");
	server::test::Room room(source.program());
	const json all = staff();
	for(const json& one : all) room.give("staff", one);
	Viewer agent = server::test::Room::staff("owner");
	agent.agent = "bot";
	CHECK(server::test::refused(room.run(agent, "givePin", {{"pin", 1234}})).rule == "nobodyHasNone");
}

TEST_CASE("private fields, served: the routes, what is kept and the live binding give an agent none") {
	const Served served;
	for(const char* path : {"/api/staffList", "/api/staffWithShifts", "/api/oneOfThem", "/api/renamed",
	                        "/api/records?model=staff", "/own/pin", "/own/pin-as"}) {
		CHECK_MESSAGE(tells(served.get(path, served.person)), path);
		const std::string answer = served.get(path, served.agent);
		CHECK_MESSAGE(answer.contains(" 200 "), answer);
		CHECK_MESSAGE(!tells(answer), answer);
	}
	CHECK(served.get("/api/byPin", served.agent).contains(" 404 "));
	CHECK(served.get("/api/withPin?pin=330033033", served.agent).contains(" 404 "));
	CHECK(served.get("/api/contract", served.person).contains("byPin"));
	CHECK_FALSE(served.get("/api/contract", served.agent).contains("byPin"));
	CHECK_FALSE(served.get("/api/openapi.json", served.agent).contains("byPin"));

	// What the server keeps of a person's calls, which whoever keeps it reads, an agent of theirs too
	const std::string ran = served.post("/api/givePin", served.person, {{"pin", 440044044}}, "Idempotency-Key: k1\r\n");
	CHECK_MESSAGE(ran.contains("440044044"), ran);
	REQUIRE(served.serving->home().settle(affresco::test::patience));
	for(const char* path : {"/api/runs", "/api/traces", "/api/logs", "/api/measurements"}) {
		const std::string kept = served.get(path, served.agent);
		CHECK_MESSAGE(kept.contains(" 200 "), kept);
		CHECK_MESSAGE(!tells(kept), kept);
	}
	CHECK(served.get("/api/runs", served.agent).contains("givePin"));

	Someone live(served.serving->port(), {{"token", served.agent}, {"client", "owner"}});
	(void)live.hear("welcome");
	int id = 0;
	for(const char* query : {"staffList", "renamed", "oneOfThem"}) {
		live.say(call("watch", ++id, {{"query", query}}));
		CHECK_FALSE(tells(live.hear("result").dump()));
	}
	live.say(call("watch", ++id, {{"query", "byPin"}}));
	CHECK(live.hear("refused")["kind"] == "missing");
}

TEST_CASE("private fields, served: GraphQL, MCP and who answers in words give an agent none") {
	const Served served;
	const auto graphql = [&](const std::string& token, const std::string& operation) {
		return served.post("/graphql", token, {{"query", operation}});
	};
	CHECK(tells(graphql(served.person, "{ staffList { person pin } }")));
	CHECK(graphql(served.agent, "{ staffList { person } }").contains("ada"));
	CHECK_FALSE(tells(graphql(served.agent, "{ staffList { person pin } }")));
	CHECK_FALSE(tells(graphql(served.agent, "{ byPin { person } }")));
	CHECK_FALSE(graphql(served.agent, "{ byPin { person } }").contains("\"data\":{"));
	CHECK_FALSE(tells(graphql(served.agent, "{ renamed }")));

	for(const std::string& token : {served.person, served.agent}) { // whoever speaks this protocol reads as an agent
		test::Agent tools(served.serving->port(), token);
		for(const char* query : {"staffList", "renamed", "oneOfThem"}) {
			const json said = tools.tool(query);
			CHECK_MESSAGE(said.dump().contains("structuredContent"), said.dump());
			CHECK_MESSAGE(!tells(said.dump()), query);
		}
		CHECK_FALSE(tools.tool("byPin").dump().contains("ada"));
	}

	const std::string said = served.post("/api/ask", served.person, {{"words", "Who works here?"}});
	CHECK_MESSAGE(said.contains("That is all."), said);
	CHECK(served.answers->heard.contains("staff_ada")); // it was told of them, for the person
	CHECK_MESSAGE(!tells(served.answers->heard), served.answers->heard);
	CHECK_FALSE(served.answers->heard.contains("byPin"));
	CHECK_FALSE(tells(served.get("/api/asks", served.agent)));
}

} // namespace affresco::serving
