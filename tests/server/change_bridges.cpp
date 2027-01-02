/// @file
/// Callers that still know the app as it was: a migration read backwards answers them, and so does a name that was
/// given up; what nothing answers is told to be behind (RFC 0009 section 10.3).

#include "Asked.hpp"

#include <affresco/contract/Compare.hpp>
#include <affresco/contract/Contract.hpp>

using namespace affresco;
using namespace affresco::server;
using namespace affresco::server::test;

namespace {

/// The dishes, once a price says its currency. @param steps The steps of the migration. @return The source.
Edited priced(const std::string& steps) {
	Edited edited;
	edited.replace("menu", "models.lisp", "dishes", ":version 1",
	               ":version 2 :migrations [{:from 1 :to 2 :steps [" + steps + "]}]");
	return edited;
}

/// The change of the RFC: a price becomes an amount and its currency, in place. @return The source.
Edited inPlace() {
	Edited edited = priced("{:convert price :with {:amount value :currency \"EUR\"} :inverse (:amount value)}");
	edited.replace("menu", "models.lisp", "dishes",
	               ":price (integer :minimum 0 :required true :description \"In cents.\")",
	               ":price (object :required true :fields {:amount (integer :minimum 0 :required true) "
	               ":currency (string :maxLength 3 :required true)})");
	return edited;
}

/// The same as two fields, and the query gives both by name. @return The source.
Edited apart() {
	Edited edited = priced("{:split price :into [amount currency] :with [value \"EUR\"] :inverse (:amount record)}");
	edited.replace("menu", "models.lisp", "dishes",
	               ":price (integer :minimum 0 :required true :description \"In cents.\")",
	               ":amount (integer :minimum 0 :required true) :currency (string :maxLength 3 :required true)");
	edited.replace("menu", "rules.lisp", "menuIsOpen", "price", "amount currency");
	edited.replace("orders", "controller.lisp", "tableOrder", "[name price]", "[name amount currency]");
	return edited;
}

/// A change of the whole app. @param edited The source after it. @param places The definitions it changes, each its
/// area, file and name. @return The revision.
json revisionOf(Edited edited, const std::vector<std::array<std::string, 3>>& places) {
	json set = json::object();
	for(const auto& [area, file, name] : places)
		set[std::string("/server/program/").append(area).append("/").append(file).append("/").append(name)] =
		    edited.text(area, file, name);
	return {{"set", set}};
}

/// A read by somebody who knows an older contract. @param query The query. @param knows The models'
/// versions there. @param pull What to take, or null. @return The request.
Request knowing(const std::string& query, std::shared_ptr<const std::map<std::string, int>> knows,
                json pull = nullptr) {
	Request request;
	request.verb = Verb::Read;
	request.name = query;
	request.pull = std::move(pull);
	request.knows = std::move(knows);
	return request;
}

/// A dish of an answer. @param answer The answer. @param name The dish's name. @return It.
json dishOf(const Answer& answer, const std::string& name) {
	const json value = done(answer).value;
	for(const json& dish : value)
		if(dish.value("name", "") == name) return dish;
	return nullptr;
}

/// What the carbonara costs, with its currency. @return It.
json fourteen() { return {{"amount", 1400}, {"currency", "EUR"}}; }

} // namespace

TEST_CASE("a price gains its currency, and whoever knew it as a number still gets one") {
	Asked asked;
	const auto then = asked.room.server.program().versions();
	const auto seat = Room::guest(7);
	const Edited edited = inPlace();
	const json revision = revisionOf(edited, {{"menu", "models.lisp", "dishes"}});
	const json shown = asked.propose(asked.owner, "A price says its currency", revision);
	REQUIRE_MESSAGE(shown["type"] == "checked", shown.dump(1));
	CHECK_MESSAGE(shown["impact"]["model"][0]["class"] == "transforming", shown["impact"]["model"].dump(1));
	CHECK_MESSAGE(shown["impact"]["contract"]["kind"] == "bridged", shown["impact"]["contract"].dump(1));
	const json committed = asked.land(asked.owner, shown, revision);
	REQUIRE_MESSAGE(committed["type"] == "committed", committed.dump(1));

	CHECK(dishOf(asked.room.server.call(seat, knowing("menu", nullptr)), "Carbonara")["price"] == fourteen());
	CHECK(dishOf(asked.room.server.call(seat, knowing("menu", then)), "Carbonara")["price"] == 1400);
	CHECK(dishOf(asked.room.server.call(seat, knowing("menu", then, json::array({"name", "price"}))), "Carbonara") ==
	      json{{"id", "dish_carbonara"}, {"name", "Carbonara"}, {"price", 1400}});
	REQUIRE(asked.changes.versionsAt(asked.first));
	CHECK(asked.changes.versionsAt(asked.first)->at("dishes") == 1);
	CHECK(asked.changes.versionsAt(asked.changes.program()->commit())->at("dishes") == 2);
	CHECK_FALSE(asked.changes.versionsAt(std::string(64, '0')));
	CHECK_FALSE(asked.changes.versionsAt("HEAD~1"));

	// Taken back, the records are as they were
	const json back = {{"type", "propose"}, {"id", 5}, {"revert", committed["commit"]}};
	const json review = asked.changes.take(asked.owner, back);
	REQUIRE_MESSAGE(review["type"] == "checked", review.dump(1));
	const json reverted = asked.changes.take(asked.owner, asked.signedFor(asked.owner, review, back));
	REQUIRE_MESSAGE(reverted["type"] == "committed", reverted.dump(1));
	CHECK(dishOf(asked.room.server.call(seat, knowing("menu", nullptr)), "Carbonara")["price"] == 1400);
}

TEST_CASE("a price split in two is put together for whoever knew it whole") {
	Asked asked;
	const auto then = asked.room.server.program().versions();
	const auto seat = Room::guest(7);
	const Edited edited = apart();
	const auto before = asked.changes.program();
	asked.room.server.use(edited.program());
	CHECK(dishOf(asked.room.server.call(seat, knowing("menu", nullptr)), "Carbonara")["amount"] == 1400);
	const json was = dishOf(asked.room.server.call(seat, knowing("menu", then)), "Carbonara");
	CHECK(was["price"] == 1400);
	CHECK_FALSE(was.contains("amount"));
	CHECK(dishOf(asked.room.server.call(seat, knowing("menu", then, json::array({"name", "price"}))),
	             "Carbonara")["price"] == 1400);
	CHECK(refused(asked.room.server.call(seat, knowing("menu", nullptr, json::array({"name", "price"})))).kind ==
	      RefusalKind::Missing);
	// What a rule hides stays hidden, whatever it was called
	CHECK(dishOf(asked.room.server.call(seat, knowing("menu", then)), "Secret").is_null());

	const auto bridges = contract::bridgesOf(*before, *edited.program());
	const auto compared = contract::compare(contract::contractOf(*before, "guest"),
	                                        contract::contractOf(*edited.program(), "guest"), bridges);
	CHECK(compared.change == contract::Change::Bridged);
}

TEST_CASE("a field a viewer may not read isn't given by its old name either") {
	Asked asked;
	const auto then = asked.room.server.program().versions();
	Edited edited = apart();
	edited.replace("menu", "rules.lisp", "menuIsOpen", "amount currency", "currency");
	asked.room.server.use(edited.program());
	const json was = dishOf(asked.room.server.call(Room::guest(7), knowing("menu", then)), "Carbonara");
	CHECK(was["name"] == "Carbonara");
	CHECK_FALSE(was.contains("price"));
	CHECK(refused(asked.room.server.call(Room::guest(7), knowing("menu", then, json::array({"price"})))).kind ==
	      RefusalKind::Missing);
}

TEST_CASE("a step that nothing takes back has no bridge") {
	Asked asked;
	const auto then = asked.room.server.program().versions();
	Edited edited = priced("{:convert price :with (str value)}");
	edited.replace("menu", "models.lisp", "dishes", ":price (integer :minimum 0", ":price (string :maxLength 20");
	asked.room.server.use(edited.program());
	CHECK(refused(asked.room.server.call(Room::guest(7), knowing("menu", then, json::array({"price"})))).kind ==
	      RefusalKind::Behind);
	CHECK_FALSE(dishOf(asked.room.server.call(Room::guest(7), knowing("menu", then)), "Carbonara").contains("price"));
}

TEST_CASE("a query and a command keep answering to the name they had") {
	Asked asked;
	const auto before = asked.changes.program();
	Edited edited;
	const std::string menu = edited.text("menu", "controller.lisp", "menu");
	const std::string cost = edited.text("menu", "controller.lisp", "setPrice");
	edited.drop("menu", "controller.lisp", "menu").drop("menu", "controller.lisp", "setPrice");
	edited.put("menu", "controller.lisp", "carte", menu);
	edited.replace("menu", "controller.lisp", "carte", "defquery menu", "defquery carte");
	edited.replace("menu", "controller.lisp", "carte", ":from dishes", ":was menu :from dishes");
	edited.put("menu", "controller.lisp", "reprice", cost);
	edited.replace("menu", "controller.lisp", "reprice", "defcommand setPrice", "defcommand reprice");
	edited.replace("menu", "controller.lisp", "reprice", ":returns dish", ":was [setPrice] :returns dish");
	edited.replace("menu", "rules.lisp", "neverOversell", ":query menu", ":query carte");
	std::string document = edited.source().dump();
	for(std::size_t at = 0; (at = document.find("data.menu", at)) != std::string::npos;)
		document.replace(at, 9, "data.carte");
	for(std::size_t at = 0; (at = document.find("[setPrice", at)) != std::string::npos;)
		document.replace(at, 9, "[reprice");
	const auto after = std::make_shared<const Program>(json::parse(document), "c2");
	asked.room.server.use(after);

	CHECK(dishOf(asked.room.read(Room::guest(7), "menu"), "Carbonara")["price"] == 1400);
	CHECK(dishOf(asked.room.read(Room::guest(7), "carte"), "Carbonara")["price"] == 1400);
	const auto compared =
	    contract::compare(contract::contractOf(*before, "guest"), contract::contractOf(*after, "guest"),
		                  contract::bridgesOf(*before, *after));
	CHECK(compared.change == contract::Change::Bridged);
}

TEST_CASE("two who watch the same and hold different contracts are each told what theirs says") {
	Asked asked;
	const auto then = asked.room.server.program().versions();
	Edited edited = inPlace();
	edited.replace("menu", "service.lisp", "set-price", ":price price", ":price {:amount price :currency \"EUR\"}");
	const json revision =
	    revisionOf(edited, {{"menu", "models.lisp", "dishes"}, {"menu", "service.lisp", "set-price"}});
	const json shown = asked.propose(asked.owner, "A price says its currency", revision);
	REQUIRE(asked.land(asked.owner, shown, revision)["type"] == "committed");

	const auto seat = Room::staff("kitchen"); // the same person, in all the program reads of them
	std::map<std::string, std::vector<Change>> told;
	const auto watch = [&](const std::string& who, std::shared_ptr<const std::map<std::string, int>> knows) {
		Request request = knowing("menu", std::move(knows));
		request.verb = Verb::Watch;
		std::uint64_t id = 0;
		return asked.room.server.watch(
		    seat, request, who, [&told, who = who](const Change& c) { told[who].push_back(c); }, id);
	};
	CHECK(dishOf(watch("older", then), "Carbonara")["price"] == 1400);
	CHECK(dishOf(watch("newer", nullptr), "Carbonara")["price"] == fourteen());
	CHECK(dishOf(watch("older still", then), "Carbonara")["price"] == 1400);

	(void)done(asked.room.run(asked.owner, "setPrice", {{"dish", "dish_carbonara"}, {"price", 1500}}));
	REQUIRE(told["older"].size() == 1);
	REQUIRE(told["newer"].size() == 1);
	CHECK(told["older still"].size() == 1);
	const auto priceIn = [&](const std::string& who) -> json {
		for(const json& step : told[who][0].patch)
			if(step["path"].get<std::string>().contains("/price")) return step["value"];
		return nullptr;
	};
	CHECK_MESSAGE(priceIn("older") == 1500, told["older"][0].patch.dump());
	CHECK(priceIn("older still") == 1500);
	CHECK_MESSAGE(told["newer"][0].patch.dump().contains(R"("path":"/1/price/amount","value":1500)"),
	              told["newer"][0].patch.dump());
}
