/// @file
/// A role's contract: what is in it, what is never in it, and its hints (RFC 0009 sections 4 and 8).

#include "Osteria.hpp"

#include <affresco/contract/Compare.hpp>
#include <affresco/contract/Contract.hpp>
#include <affresco/lisp/Program.hpp>

#include <algorithm>
#include <set>

using namespace affresco;
using namespace affresco::server;
using namespace affresco::server::test;

namespace {

/// The names of some parts of a contract. @param parts They. @return Their names, in order.
template <typename Kind> std::vector<std::string> namesOf(const std::vector<Kind>& parts) {
	std::vector<std::string> names;
	names.reserve(parts.size());
	for(const Kind& part : parts) names.push_back(part.name);
	return names;
}

/// Names, in order.
using Names = std::vector<std::string>;

/// A server whose hidden parts have names found nowhere else. What a guest may see is `rooms` and `book`.
constexpr const char* hotel = R"lisp(
(defserver hotel "A hotel." :signIn {:code {:gives guest}} :limits {})
(defresource main "The records." :is store)
(defresource zqueue "Letters." :is queue)
(defresource zfiles "Pictures." :is files)
(defsecret zsecret "A key.")
(defmodel rooms "The rooms."
  :one room
  :fields {:number (integer :required true)
           :zcost (integer)
           :zowner (reference :to zpeople)
           :keeper (reference :to zpeople)
           :picture (file :in zfiles)}
  :has {:zbills (many :of zbills :by room)})
(defmodel zbills "Bills." :one zbill :fields {:room (reference :to rooms) :zsum (integer)})
(defmodel zpeople "Staff." :one zperson :fields {:zname (string :maxLength 10)})
(defrole guest "A guest." :from code)
(defrole zboss "The manager." :from code)
(defrule open "Anyone sees the rooms." :who guest :may [read book] :on rooms :when (= it.zcost 1)
  :fields [number keeper picture])
(defrule more "Some rooms are shown further." :who guest :may [read] :on rooms :fields [keeper])
(defrule zall "The manager does everything." :who zboss :may [read run] :on all)
(defrule zpositive "A bill is never negative." :on zbills :always (>= it.zsum 0))
(defquery freeRooms "The rooms." :from rooms :pull [number zcost {:zowner [zname]} {:zbills [zsum]} {:keeper [zname]}])
(defquery zledger "The bills." :from zbills)
(defquery zreport "The books." :for zboss [] 1)
(defcommand book "Books a room."
  :arguments {:room {:type (reference :to rooms :required true)} :by {:type (reference :to zpeople)}}
  :returns room
  [room by]
  (enqueue zqueue {:room room})
  (update-record "rooms" :id room :fields {:zcost 2}))
(defcommand look "Looks a room up." :returns zbill :undo {} [] nil)
(defcommand zpay "Pays a bill." [] (insert "zbills" :fields {:zsum 1}))
(defrule looking "A guest may look." :who guest :may [look] :on rooms)
(defconnection zpost "The post." :url "https://post.example" (operation zsend "Sends." :post "/zsend"))
(defworker zsender "Sends a letter to the guest." :from zqueue :as zboss [letter] (request "zpost.zsend" :with {}))
(deftopic zrang "A bell." :fields {:zwhere (string :maxLength 5)} :who zboss)
(deftopic ready "A room is ready." :fields {:room (reference :to rooms) :by (reference :to zpeople)} :who [guest])
(defroute zhook "A hook." :post "/zhook" :public true :as zboss [request] {:status 204})
)lisp";

/// A server of one file. @param text The file. @return It.
Program serverOf(const std::string& text) {
	json document = {{"format", "affrescoui-server"}, {"version", 1}};
	json& file = document["program"]["index.server.lisp"];
	for(const lisp::Entry& entry : lisp::splitEntries(text, "index.server.lisp")) file[entry.name] = entry.text;
	return Program(document, "c9");
}

} // namespace

TEST_CASE("a guest's contract holds what a guest may see, ask, do and hear") {
	const contract::Contract guest = contract::contractOf(*osteria(), "guest");
	CHECK(guest.server == "osteria");
	CHECK(guest.role == "guest");
	CHECK(guest.commit == "c1");
	CHECK(guest.ask);
	CHECK(namesOf(guest.models) == Names{"dishes", "lines", "orders"});
	CHECK(namesOf(guest.model("dishes")->fields) == Names{"name", "course", "price", "photo"});
	CHECK(guest.model("dishes")->one == "dish");
	CHECK(guest.model("dishes")->fields[2].type ==
	      json{{"type", "integer"}, {"required", true}, {"description", "In cents."}});
	CHECK(guest.model("dishes")->fields[3].type == json{{"type", "file"}});
	REQUIRE(guest.model("orders")->has.size() == 1);
	CHECK(guest.model("orders")->has[0] == contract::Relation{"lines", "lines", true});
	CHECK(namesOf(guest.queries) == Names{"menu", "tableOrder"});
	CHECK(guest.query("menu")->returns == "dishes");
	CHECK_FALSE(guest.query("menu")->one);
	CHECK(guest.query("tableOrder")->one);
	CHECK(guest.query("tableOrder")->pull ==
	      json::parse(R"(["state","total",{"lines":["count","price","note","state",{"dish":["name","price"]}]}])"));
	CHECK(namesOf(guest.commands) == Names{"cancelLine", "payBill", "placeOrder"});
	CHECK(namesOf(guest.topics) == Names{"lineReady"});
}

TEST_CASE("a command's hints are derived from its code") {
	const contract::Contract guest = contract::contractOf(*osteria(), "guest");
	const contract::Command& place = *guest.command("placeOrder");
	CHECK(place.returns == "orders");
	CHECK(place.undo == "While the kitchen hasn't started any of its lines.");
	CHECK(place.refuses ==
	      Names{"kitchenHours", "atATable", "neverOversell", "totalsAddUp", "paidIsFinal", "cookedIsCooked"});
	CHECK(place.outside == Names{"Prints an order's ticket on the kitchen's printer."});
	CHECK_FALSE(place.reads);
	const contract::Command& cancel = *guest.command("cancelLine");
	CHECK_FALSE(cancel.undo);
	CHECK(cancel.refuses == Names{"totalsAddUp", "paidIsFinal", "cookedIsCooked"});
	CHECK(cancel.outside.empty());
	const contract::Command& pay = *guest.command("payBill");
	CHECK(pay.refuses == Names{"somethingToPay"});
	CHECK(pay.outside == Names{"Charges the card.", "Prints the receipt."});
	const contract::Contract kitchen = contract::contractOf(*osteria(), "kitchen");
	CHECK(kitchen.command("markSoldOut")->refuses == Names{"neverOversell"});
	CHECK(kitchen.command("moveLine")->refuses == Names{"cookedIsCooked"});
	const contract::Contract owner = contract::contractOf(*osteria(), "owner");
	CHECK(owner.command("endDay")->refuses == Names{"neverOversell"});
}

TEST_CASE("the rules are there by name and sentence, a middleware among them") {
	const contract::Contract guest = contract::contractOf(*osteria(), "guest");
	const auto sentence = [&](const std::string& name) {
		const auto found = std::ranges::find(guest.rules, name, &std::pair<std::string, std::string>::first);
		return found == guest.rules.end() ? std::string() : found->second;
	};
	CHECK(guest.rules.size() == 11);
	CHECK(sentence("menuIsOpen") == "Anyone at a table reads the menu.");
	CHECK(sentence("neverOversell") == "A dish is never ordered when none is left.");
	CHECK(sentence("kitchenHours") == "The kitchen takes orders from six in the evening until eleven at night.");
	CHECK(sentence("kitchenWorksTonight") == "");
}

TEST_CASE("a contract names nothing its role may not see") {
	const Program program = serverOf(hotel);
	const contract::Contract guest = contract::contractOf(program, "guest");
	const std::string text = contract::write(guest);
	const std::size_t leak = std::min({text.find(" z"), text.find(":z"), text.find("[z"), text.find("\"z")});
	CHECK_MESSAGE(leak == std::string::npos, text);
	CHECK(namesOf(guest.models) == Names{"rooms"});
	CHECK(namesOf(guest.model("rooms")->fields) == Names{"number", "keeper", "picture"});
	CHECK(guest.model("rooms")->fields[1].type == json{{"type", "string"}}); // it refers to a model a guest never sees
	CHECK_FALSE(guest.model("rooms")->fields[0].type.contains("required"));  // the rule "more" gives a room without it
	CHECK(guest.query("freeRooms")->pull == json::array({"number"}));
	CHECK(guest.command("book")->arguments[1].type == json{{"type", "string"}});
	CHECK(guest.command("book")->outside == Names{"Sends a letter to the guest."});
	CHECK(guest.command("look")->returns == "");
	CHECK(guest.command("look")->reads);
	CHECK(guest.command("look")->undo == "");
	CHECK(guest.topic("ready")->fields[1].type == json{{"type", "string"}});
	const contract::Contract boss = contract::contractOf(program, "zboss");
	CHECK(boss.command("zpay")->refuses == Names{"zpositive"});
	CHECK(boss.model("rooms")->fields.size() == 5);
}

TEST_CASE("no name of the example's that is hidden from a role is a name in its contract") {
	for(const auto& [role, definition] : osteria()->roles()) {
		const contract::Contract made = contract::contractOf(*osteria(), role);
		const std::string text = contract::write(made);
		for(const char* kind :
		    {"defresource", "defsecret", "defconnection", "defworker", "defjob", "defworkflow", "defroute"})
			for(const Definition* hidden : osteria()->all(kind))
				for(const std::string& written : {":" + hidden->name + " ", ":" + hidden->name + "\n"})
					CHECK_MESSAGE(!text.contains(written), role << " is told of " << hidden->name);
		for(const auto& [name, model] : osteria()->models())
			CHECK((made.model(name) == nullptr) == osteria()->letting({role}, "read", name).empty());
		for(const auto& [name, command] : osteria()->commands())
			CHECK((made.command(name) != nullptr) == osteria()->offers(command, {role}));
	}
}

TEST_CASE("a contract is written the same each time, and reads back as it was") {
	for(const char* role : {"guest", "kitchen", "owner"}) {
		const contract::Contract made = contract::contractOf(*osteria(), role);
		const std::string text = contract::write(made);
		CHECK(contract::write(contract::contractOf(*osteria(), role)) == text);
		const contract::Contract back = contract::read(text);
		CHECK(back == made);
		CHECK(contract::write(back) == text);
	}
	CHECK_THROWS_AS((void)contract::contractOf(*osteria(), "cook"), DocumentError);
}

TEST_CASE("a file that isn't a contract is refused, naming the place") {
	const auto refusal = [](const json& document) -> std::string {
		try {
			(void)contract::contractFrom(document);
		} catch(const DocumentError& error) {
			return error.what();
		}
		return "it was read";
	};
	const json good = contract::toJson(contract::contractOf(*osteria(), "guest"));
	CHECK(refusal(good) == "it was read");
	const auto with = [&](const std::string& pointer, const json& value) {
		json document = good;
		document[json::json_pointer(pointer)] = value;
		return refusal(document);
	};
	CHECK(refusal(json::array()).contains("format"));
	CHECK(with("/version", 2).contains("version"));
	CHECK(with("/models/dishes/fields/name/type", "code").contains("models.dishes.fields.name"));
	CHECK(with("/queries/menu/returns", "ghost").contains("queries.menu.returns"));
	CHECK(with("/commands/placeOrder/undo", 3).contains("commands.placeOrder.undo"));
	CHECK(with("/rules/menuIsOpen", 3).contains("rules.menuIsOpen"));
	json deep = {{"type", "string"}};
	for(int i = 0; i < 20; ++i) deep = {{"type", "list"}, {"of", deep}};
	CHECK(with("/models/dishes/fields/name", deep).contains("nest"));
	json pull = json::array();
	for(int i = 0; i < 20; ++i) pull = json::array({json{{"lines", pull}}});
	CHECK(with("/queries/menu/pull", pull).contains("pull"));
	json many = json::object();
	for(std::size_t i = 0; i <= contract::Limits::names; ++i) many["f" + std::to_string(i)] = {{"type", "string"}};
	CHECK(with("/models/dishes/fields", many).contains("at most"));
	CHECK(with("/unknown", 1) == "it was read");
	CHECK_THROWS_AS((void)contract::read(std::string(contract::Limits::bytes + 1, ' ')), DocumentError);
	CHECK_THROWS_AS((void)contract::read("(defn x [] 1)"), DocumentError);
	const auto typed = [](const std::string& type) {
		return contract::read("{:format affrescoui-contract :version 1 :server s :role guest :commit a "
		                      ":models {:dishes {:one dish :fields {:name " +
		                      type + "}}}}");
	};
	// What a type holds is read as it is compared, also where its kind has no use for it
	for(const char* odd : {"(string :fields word)", "(string :values 3)", "(integer :of 3)", "(string :fields {:a 1})"})
		CHECK_THROWS_AS((void)typed(odd), DocumentError);
	const contract::Contract held = typed("(string :fields {:a (integer)})");
	CHECK(contract::compare(held, held).change == contract::Change::Same);
}

TEST_CASE("an argument reads the same whichever way its sentence is written") {
	json document = contract::toJson(contract::contractOf(*osteria(), "guest"));
	json& course = document["queries"]["menu"]["arguments"]["course"];
	CHECK(course["description"] == "Only this course.");
	const contract::Contract made = contract::contractFrom(document);
	json type = course;
	type.erase("description");
	course = {{"type", type}, {"description", "Only this course."}};
	CHECK(contract::contractFrom(document) == made);
}
