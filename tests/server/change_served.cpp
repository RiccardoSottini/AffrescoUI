/// @file
/// A served app changed while people use it, over real connections: the allergens change of RFC 0009 section 10.1, its
/// revision as rfcs/prototypes/0009-client-server/osteria/edits.json has it, and taking it back.

#include "Changed.hpp"
#include "Parts.hpp"
#include "Served.hpp"

#include <affresco/change/Changes.hpp>
#include <affresco/remote/Uses.hpp>

#include <array>
#include <fstream>

namespace affresco::serving {

namespace {

using test::call;
using test::Evening;
using test::HttpClient;
using test::Someone;

/// Osteria open, with its owner's key and the assistant they gave a token to.
struct Open {
	Open() {
		REQUIRE_FALSE(giveKey(evening.infrastructure, "leo", key.key()));
		assistant = evening.serving->signIn().give({.way = "token", .id = "leo", .to = "agent/assistant"});
	}
	/// The owner. @return Them, welcomed.
	std::unique_ptr<Someone> owner() const {
		return evening.welcomed({{"token", evening.owner}, {"client", "console"}});
	}
	/// Their assistant. @return It, welcomed.
	std::unique_ptr<Someone> agent() const { return evening.welcomed({{"token", assistant}, {"client", "assistant"}}); }
	/// Signs over what was shown. @param shown The review. @param decision What is decided, "commit" for one's own
	/// change.
	/// @param words What is said with it. @return The `saw` and `signature` to add to a message.
	json signedOver(const json& shown, const std::string& decision, const std::string& words = "") const {
		const std::string saw = change::hashOf(shown);
		return {{"saw", saw},
		        {"signature", key.sign({.server = "osteria",
		                                .proposal = decision == "commit" ? "" : shown["proposal"].get<std::string>(),
		                                .decision = decision,
		                                .saw = saw,
		                                .words = words,
		                                .by = "leo"})}};
	}

	Evening evening{{}, test::usualDishes(), true};          ///< The restaurant.
	change::SigningKey key{std::array<std::uint8_t, 32>{9}}; ///< The owner's, on their own device.
	std::string assistant;                                   ///< Their assistant's token.
};

/// The next message of a type to someone who also watches: what their watches are told meanwhile is passed over.
/// @param who Them. @param type It. @return The message.
json heard(Someone& who, const std::string& type) {
	json message = who.hear();
	while(message.is_object() && message["type"] == "change") message = who.hear();
	REQUIRE_MESSAGE((message.is_object() && message["type"] == type), message.dump());
	return message;
}

/// A revision of the RFC's example. @param name How its name begins. @return `{"message", "revision"}`.
json edit(const std::string& name) {
	std::ifstream file(std::string(AFFRESCOUI_EXAMPLES) + "/../rfcs/prototypes/0009-client-server/osteria/edits.json");
	const json edits = json::parse(file);
	for(const auto& [key, says] : edits.items())
		if(key.starts_with(name)) return {{"message", says["message"]}, {"revision", {{"set", says["set"]}}}};
	throw std::runtime_error("no edit " + name);
}

/// The owner takes a change back, which takes a field away. @param open The restaurant. @param owner Them.
/// @param commit The change.
void takeBack(const Open& open, Someone& owner, const json& commit) {
	const json back = {{"revert", commit}};
	owner.say(call("propose", 7, back));
	const json shown = owner.hear("checked");
	CHECK(shown["impact"]["model"][0]["class"] == "destructive");
	json again = call("propose", 8, back);
	again.update(open.signedOver(shown, "commit", shown["message"]));
	owner.say(again);
	(void)owner.hear("committed");
}

/// The assistant proposes that dishes say their allergens, and decides nothing. @param open The restaurant.
/// @param agent The assistant. @return What its proposal was answered with.
json assistantProposes(const Open& open, Someone& agent) {
	agent.say(call("propose", 2, edit("proposed: allergens on dishes")));
	json first = agent.hear("proposed");
	CHECK(first["author"] == "agent/assistant of leo");
	// The guest's call was recorded and is asked of the change; what they asked isn't shown to whoever proposes it
	const json& replay = first["evidence"]["replay"];
	CHECK_MESSAGE(
	    replay["says"].get<std::string>().starts_with("Recorded calls asked again: 1. Answered as before: 1,"),
	    replay.dump());
	CHECK_FALSE(replay.dump().contains("table-7"));
	CHECK_FALSE(replay.contains("details"));
	CHECK(first["impact"]["access"]["widened"] == false);
	CHECK_MESSAGE(first["asks"].dump().contains("menuIsOpen"), first["asks"].dump(1));
	CHECK(first["evidence"]["cases"]["verdict"] == "sampled");

	// The assistant decides nothing, whatever it signs
	json decision = call("decide", 3, {{"proposal", first["proposal"]}, {"decision", "accept"}});
	decision.update(open.signedOver(first, "accept"));
	agent.say(decision);
	CHECK(agent.hear("refused")["kind"] == "rule");
	return first;
}

/// The owner adds the line that is theirs to add, sees what the whole of it does, and decides.
/// @param open The restaurant. @param owner Them. @param first What the assistant's proposal was answered with.
/// @return The commit.
json ownerDecides(const Open& open, Someone& owner, const json& first) {
	json asked = edit("proposed: guests may read");
	asked["onto"] = first["proposal"];
	owner.say(call("propose", 3, asked));
	const json both = owner.hear("proposed");
	CHECK(both["parts"].size() == 2);
	CHECK(both["impact"]["access"]["more"] == json::array({"A guest may now read dishes: allergens."}));
	CHECK(both["impact"]["contract"]["kind"] == "additive");
	CHECK_MESSAGE(both["impact"]["contract"].dump().contains(R"("known":1)"), both["impact"]["contract"].dump(1));
	CHECK(both["impact"]["view"] == 2);
	for(const auto& [name, piece] : both["evidence"].items())
		if(name != "states") CHECK_MESSAGE(piece["verdict"] != "broken", name, ": ", piece.dump());
	// What is broken was before: a dish's price changes after an order, and the order's total no longer adds up
	CHECK_MESSAGE(both["evidence"]["states"].dump().contains("totalsAddUp"), both["evidence"]["states"].dump());

	const json decision = call("decide", 4, {{"proposal", both["proposal"]}, {"decision", "accept"}});
	json stale = decision;
	stale.update(open.signedOver(first, "accept")); // what the assistant was shown, before the owner's line
	owner.say(stale);
	CHECK(owner.hear("refused")["kind"] == "behind");
	json agreed = decision;
	agreed.update(open.signedOver(both, "accept"));
	owner.say(agreed);
	const json committed = owner.hear("committed");
	CHECK(owner.hear("contract")["role"] == "owner"); // theirs grew too
	return committed["commit"];
}

/// Who is there is told, and asks for what is new without connecting again. @param open The restaurant.
/// @param guest Who is there. @param commit The change.
void guestGoesOn(const Open& open, Someone& guest, const json& commit) {
	const json contract = heard(guest, "contract");
	CHECK(contract["role"] == "guest");
	CHECK(contract["kind"] == "additive");
	CHECK(contract["commit"] == commit);
	const json revision = heard(guest, "revision");
	CHECK(revision["set"].contains("/program/menu.lisp/without"));
	CHECK(revision["set"].value("/data/queries/menu/with/without", "") == "{{state.without}}");
	guest.say(call("read", 5, {{"query", "menu"}, {"with", {{"course", "main"}, {"without", {"milk"}}}}}));
	const json answer = heard(guest, "result");
	CHECK(answer["value"].size() == 2);
	HttpClient http(open.evening.serving->port());
	CHECK(http.ask("GET", "/menu.json").contains("allergens"));
	CHECK(http.ask("POST", "/graphql",
	               "Authorization: Bearer " + open.evening.device() + "\r\nContent-Type: application/json\r\n",
	               R"({"query":"{ menu { name allergens } }"})")
	          .contains("allergens\":[]"));
}

} // namespace

TEST_CASE("changed while served: allergens on dishes, by an assistant and the owner, and taken back") {
	const Open open;
	const auto guest = open.evening.guest();
	guest->say(call("watch", 1, {{"query", "menu"}, {"with", {{"course", "main"}}}}));
	CHECK_FALSE(guest->hear("result")["value"].dump().contains("allergens"));
	remote::Uses uses;
	uses.read("menu", {"name", "price"});
	guest->say(call("uses", 2, {{"hash", uses.hash()}, {"uses", uses.toJson()}}));
	(void)guest->hear("done");

	guest->say(call("read", 3, {{"query", "menu"}, {"with", {{"course", "main"}}}}));
	(void)guest->hear("result");

	const auto agent = open.agent();
	const json first = assistantProposes(open, *agent);
	const auto owner = open.owner();
	const json commit = ownerDecides(open, *owner, first);
	guestGoesOn(open, *guest, commit);

	// Orders are taken as before, and their tickets printed: the work goes on with the new program
	guest->say(call("run", 6, {{"command", "placeOrder"}, {"key", "k1"}, {"with", server::test::carbonara()}}));
	(void)heard(*guest, "done");
	for(int turn = 0; turn < 200 && open.evening.elsewhere.calls("print").empty(); ++turn)
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	CHECK_FALSE(open.evening.elsewhere.calls("print").empty());

	// A week later the owner takes it back
	takeBack(open, *owner, commit);
	CHECK_FALSE(HttpClient(open.evening.serving->port()).ask("GET", "/menu.json").contains("allergens"));
}

TEST_CASE("changed while served: what the listener was given isn't changed, and says so by its name") {
	const Open open;
	const auto owner = open.owner();
	struct Part {
		std::string folder, file, name, was, is;
	};
	for(const Part& part :
	    {Part{"", "index.server.lisp", "osteria", ":live \"/live\"", ":live \"/other\""},
	     Part{"", "index.server.lisp", "osteria", ":bodyKb 64", ":bodyKb 65"},
	     Part{"payments", "connections.lisp", "payments", "payments.example.com", "elsewhere.example"}}) {
		server::test::Edited next;
		const std::string address =
		    "/server/program/" + part.folder + (part.folder.empty() ? "" : "/") + part.file + "/" + part.name;
		const json message = {{"message", "Another way in"},
		                      {"revision",
		                       {{"set",
		                         {{address, next.replace(part.folder, part.file, part.name, part.was, part.is)
		                                        .text(part.folder, part.file, part.name)}}}}}};
		owner->say(call("propose", 2, message));
		const json shown = owner->hear("checked");
		json again = call("propose", 3, message);
		again.update(open.signedOver(shown, "commit", shown["message"]));
		owner->say(again);
		const json refused = owner->hear("refused");
		CHECK_MESSAGE(refused["message"].get<std::string>().contains("when it starts again"), refused.dump());
	}
	owner->say(call("read", 4, {{"query", "menu"}})); // and nothing else changed
	CHECK(owner->hear("result")["value"].size() == 3);
}

TEST_CASE("changed while served: a price gains its currency, and who is connected goes on as they were") {
	const Open open;
	const auto guest = open.evening.guest();
	const auto kitchen = open.evening.kitchen();
	kitchen->say(call("watch", 2, {{"query", "kitchenBoard"}}));
	(void)kitchen->hear("result");
	const auto price = [](Someone& who, int id) -> json {
		who.say(call("read", id, {{"query", "menu"}, {"with", {{"course", "dessert"}}}}));
		return heard(who, "result")["value"][0].at("price");
	};
	CHECK(price(*guest, 2) == 700);

	server::test::Edited next;
	next.replace("menu", "models.lisp", "dishes", ":version 1",
	             ":version 2 :migrations [{:from 1 :to 2 :steps [{:convert price :with {:amount value :currency "
	             "\"EUR\"} :inverse (:amount value)}]}]");
	next.replace("menu", "models.lisp", "dishes",
	             ":price (integer :minimum 0 :required true :description \"In cents.\")",
	             ":price (object :required true :fields {:amount (integer :minimum 0 :required true) "
	             ":currency (string :maxLength 3 :required true)})");
	const json message = {{"message", "A price says its currency, and the kitchen's board goes"},
	                      {"revision",
	                       {{"set",
	                         {{"/server/program/menu/models.lisp/dishes", next.text("menu", "models.lisp", "dishes")},
	                          {"/server/program/kitchen/controller.lisp/kitchenBoard", nullptr}}}}}};
	const auto owner = open.owner();
	owner->say(call("propose", 2, message));
	const json shown = owner->hear("checked");
	CHECK_MESSAGE(shown["impact"]["contract"]["roles"]["guest"]["kind"] == "bridged",
	              shown["impact"]["contract"].dump(1));
	CHECK(shown["impact"]["contract"]["roles"]["kitchen"]["kind"] == "breaking");
	json again = call("propose", 3, message);
	again.update(open.signedOver(shown, "commit", shown["message"]));
	owner->say(again);
	const json committed = owner->hear("committed");

	const json gone = heard(*kitchen, "refused"); // nothing answers its board any more
	CHECK_MESSAGE(gone["kind"] == "behind", gone.dump());
	CHECK(heard(*guest, "contract")["kind"] == "bridged");
	CHECK(price(*guest, 3) == 700); // it goes on with the contract it has, until it takes the new one
	guest->say({{"type", "hello"}, {"protocol", 1}, {"contract", committed["commit"]}});
	CHECK(heard(*guest, "welcome")["contract"] == committed["commit"]);
	CHECK(price(*guest, 4) == json{{"amount", 700}, {"currency", "EUR"}});

	// And one that comes back later with the old contract, or with one nobody knows
	Someone late(open.evening.serving->port(), {{"code", open.evening.code}, {"contract", shown["base"]}});
	CHECK_FALSE(late.hear("welcome").contains("behind"));
	CHECK(price(late, 2) == 700);
	Someone lost(open.evening.serving->port(), {{"code", open.evening.code}, {"contract", std::string(64, 'a')}});
	CHECK(lost.hear("welcome")["behind"] == true);
	CHECK(price(lost, 2) == json{{"amount", 700}, {"currency", "EUR"}});
}

TEST_CASE("frozen: the server runs what its files say, and refuses every change") {
	const test::Folder folder;
	const std::filesystem::path copy = folder.path / "osteria";
	std::filesystem::copy(std::string(AFFRESCOUI_EXAMPLES) + "/osteria", copy,
	                      std::filesystem::copy_options::recursive);
	const std::filesystem::path document = copy / "infrastructure/laptop.infrastructure.lisp";
	std::string text = textOf(document);
	const std::string live = ":changes live";
	REQUIRE(text.contains(live));
	std::ofstream(document, std::ios::binary) << text.replace(text.find(live), live.size(), ":changes frozen");
	ServerApp app = readApp(copy);
	Infrastructure infrastructure = infrastructureOf(app, "laptop");
	CHECK(infrastructure.frozen);
	infrastructure.listen = "127.0.0.1:0";
	const std::shared_ptr<const server::Program> said = app.program;
	std::vector<std::unique_ptr<Part>> parts = usualParts();
	parts.insert(parts.begin(), changing(app, infrastructure));
	CHECK(app.program->document() == said->document());
	Options options;
	options.infrastructure = infrastructure;
	options.lines = false;
	options.given = {
	    {"staff", json::array({{{"id", "staff_leo"}, {"person", "leo"}, {"name", "Leo"}, {"role", "owner"}}})}};
	Serving serving(app, std::move(options), std::move(parts));
	const std::string token = serving.signIn().give({.way = "token", .id = "leo"});
	Someone owner(serving.port(), {{"token", token}, {"client", "console"}});
	(void)owner.hear("welcome");
	owner.say(call("propose", 2, edit("proposed: guests may read")));
	const json refused = owner.hear("refused");
	CHECK_MESSAGE(refused["message"].get<std::string>().contains("infrastructure"), refused.dump());
}

TEST_CASE("served again, an app is what its history says, until its files change") {
	const test::Folder folder;
	const std::string example = std::string(AFFRESCOUI_EXAMPLES) + "/osteria";
	const Infrastructure infrastructure = laptop(folder.path, *readApp(example).program);
	{
		change::Changes changes(change::appOf(readApp(example).program->document(), readApp(example).clients), {});
		(void)changes.openHistory(infrastructure.store.file.string() + ".changes/history");
	}
	ServerApp app = readApp(example);
	const std::string read = app.program->commit();
	const auto part = changing(app, infrastructure);
	CHECK(app.program->commit() != read); // the history's
	CHECK(app.program->commit().size() == 64);
	CHECK_THROWS((void)changing(app, infrastructure)); // another process has it: two would write one history
}

} // namespace affresco::serving
