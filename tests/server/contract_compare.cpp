/// @file
/// What a change of a server means to its clients: additive, bridged or breaking, and why (RFC 0009 section 4).

#include "Osteria.hpp"

#include <affresco/contract/Compare.hpp>

using namespace affresco;
using namespace affresco::contract;
using server::test::osteria;

namespace {

/// A guest's contract, changed. @param pointer Where. @param value What to put there; discarded: take it out.
/// @return It, compared with what it was.
Comparison after(const std::string& pointer, const json& value) {
	const Contract before = contractOf(*osteria(), "guest");
	json document = toJson(before);
	const json::json_pointer at(pointer);
	if(value.is_discarded()) document[at.parent_pointer()].erase(at.back());
	else document[at] = value;
	return compare(before, contractFrom(document));
}
/// What takes a part out. @return It.
json gone() { return json(json::value_t::discarded); }

/// Checks one change. @param made What was compared. @param change The kind expected. @param at Its place.
/// @param why Part of the reason.
void check(const Comparison& made, Change change, const std::string& at, const std::string& why) {
	INFO(made.differences.size());
	REQUIRE(made.differences.size() == 1);
	CHECK(made.change == change);
	CHECK(made.differences[0].at == at);
	CHECK_MESSAGE(made.differences[0].why.contains(why), made.differences[0].why);
}

} // namespace

TEST_CASE("the same contract is the same, whatever its sentences say") {
	CHECK(after("/commit", "other").change == Change::Same);
	CHECK(after("/queries/menu/about", "Dishes.").change == Change::Same);
	CHECK(after("/queries/menu/about", "Dishes.").differences.empty());
}

TEST_CASE("more than before is additive") {
	check(after("/models/dishes/fields/allergens", {{"type", "string"}}), Change::Additive,
	      "models.dishes.fields.allergens", "new field");
	check(after("/queries/menu/arguments/without", {{"type", {{"type", "string"}}}}), Change::Additive,
	      "queries.menu.arguments.without", "may be left out");
	check(after("/commands/tip", {{"about", "Leaves a tip."}}), Change::Additive, "commands.tip", "new command");
	check(after("/commands/cancelLine/undo", true), Change::Additive, "commands.cancelLine.undo", "taken back");
	check(after("/commands/placeOrder/arguments/lines/maxItems", 50), Change::Additive,
	      "commands.placeOrder.arguments.lines", "takes more");
	check(after("/commands/placeOrder/arguments/lines/of/fields/count/required", false), Change::Additive,
	      "commands.placeOrder.arguments.lines.of.count", "left out");
	check(after("/models/dishes/fields/course/values", json::parse(R"(["starter","main","dessert","drink","side"])")),
	      Change::Additive, "models.dishes.fields.course", "side");
}

TEST_CASE("less than before, or more asked, is breaking") {
	check(after("/models/dishes/fields/price", gone()), Change::Breaking, "models.dishes.fields.price", "gone");
	check(after("/models/dishes/fields/price/type", "number"), Change::Breaking, "models.dishes.fields.price",
	      "number");
	check(after("/models/dishes/fields/price/required", gone()), Change::Breaking, "models.dishes.fields.price",
	      "may now be missing");
	check(after("/queries/tableOrder", gone()), Change::Breaking, "queries.tableOrder", "gone");
	check(after("/queries/tableOrder/pull",
	            json::parse(R"(["state",{"lines":["count","price","note","state",{"dish":["name","price"]}]}])")),
	      Change::Breaking, "queries.tableOrder.pull.total", "no longer given");
	check(after("/queries/menu/arguments/table", {{"type", "integer"}, {"required", true}}), Change::Breaking,
	      "queries.menu.arguments.table", "must be given");
	check(after("/queries/menu/arguments/course/values", json::parse(R"(["starter","main","dessert"])")),
	      Change::Breaking, "queries.menu.arguments.course", "drink");
	check(after("/commands/placeOrder/arguments/lines/maxItems", 10), Change::Breaking,
	      "commands.placeOrder.arguments.lines", "less is taken");
	check(after("/commands/placeOrder/undo", gone()), Change::Breaking, "commands.placeOrder.undo", "taken back");
	check(after("/commands/payBill/refuses", json::array({"somethingToPay", "paidIsFinal"})), Change::Breaking,
	      "commands.payBill.refuses", "paidIsFinal");
	check(after("/topics/lineReady/fields/table", gone()), Change::Breaking, "topics.lineReady.fields.table", "gone");
	check(after("/ask", gone()), Change::Breaking, "ask", "in words");
}

TEST_CASE("a migration that reads backwards bridges the field it changes") {
	json document = server::readServer(std::string(AFFRESCOUI_EXAMPLES) + "/osteria/server/index.server.lisp");
	json& dishes = document["program"]["menu"]["models.lisp"]["dishes"];
	REQUIRE(dishes.is_string());
	std::string text = dishes.get<std::string>();
	const auto put = [&](const std::string& from, const std::string& to) {
		REQUIRE(text.contains(from));
		text.replace(text.find(from), from.size(), to);
	};
	put(":version 1", ":version 2");
	put(":price (integer", ":cost (integer");
	text.insert(text.rfind(')'), "\n  :migrations [{:from 1 :to 2 :steps [{:rename price :to cost}]}]");
	dishes = text;
	json& rule = document["program"]["menu"]["rules.lisp"]["menuIsOpen"];
	std::string open = rule.get<std::string>();
	open.replace(open.find("price"), 5, "cost");
	rule = open;
	std::string pull = document["program"]["orders"]["controller.lisp"]["tableOrder"].get<std::string>();
	pull.replace(pull.rfind("price"), 5, "cost"); // the dish's, not what the line cost
	document["program"]["orders"]["controller.lisp"]["tableOrder"] = pull;
	const server::Program now(document, "c2");
	const std::vector<Bridge> bridges = bridgesOf(*osteria(), now);
	REQUIRE(bridges.size() == 1);
	CHECK(bridges[0].at == "models.dishes.fields.price");
	const Comparison without = compare(contractOf(*osteria(), "guest"), contractOf(now, "guest"));
	CHECK(without.change == Change::Breaking);
	const Comparison with = compare(contractOf(*osteria(), "kitchen"), contractOf(now, "kitchen"), bridges);
	CHECK(with.change == Change::Bridged);
	CHECK(with.differences.front().why.contains("read backwards"));
}
