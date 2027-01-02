/// @file
/// The schema of a role, derived from the example's server: what it holds, what it keeps to itself, and how it differs
/// from the one written by hand in the RFC's prototype.

#include "Graph.hpp"

#include <affresco/graphql/Schema.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>

namespace affresco::graphql {

using test::schemaFor;

namespace {

/// A file. @param path It. @return Its text.
std::string textOf(const std::string& path) {
	const std::ifstream file(path);
	std::ostringstream text;
	text << file.rdbuf();
	return text.str();
}

/// Reads the line that begins or ends a type. @param line It. @param type Gets the type's name, or "" when it has no
/// members to come. @param members Gets the line, if it begins one.
void readType(const std::string& line, std::string& type, std::set<std::string>& members) {
	std::istringstream words(line);
	std::string kind;
	words >> kind >> type;
	if(line != "}") members.insert(line.substr(0, line.find(" @specified")));
	if(line == "}" || kind == "scalar") type.clear();
}

/// The members of a schema's types, each as one line with its type's name and without its description. An example is
/// `Dish.price: Int!`. @param text The schema. @return They.
std::set<std::string> membersOf(const std::string& text) {
	std::set<std::string> members;
	std::istringstream lines(text);
	std::string type;
	std::string open; // a field whose arguments are on lines of their own
	bool inBlock = false;
	for(std::string line; std::getline(lines, line);) {
		line.erase(0, std::min(line.find_first_not_of(' '), line.size()));
		if(line.starts_with(R"(""")")) inBlock = !inBlock;
		if(inBlock || line.empty() || line.starts_with('"') || line.starts_with('#')) continue;
		if(type.empty() || line == "}") {
			readType(line, type, members);
			continue;
		}
		if(line.ends_with('(')) open = line;
		else if(!open.empty() && !line.starts_with(')')) open.append(open.ends_with('(') ? "" : ", ").append(line);
		else {
			members.insert(std::string(type).append(".").append(open).append(line));
			open.clear();
		}
	}
	return members;
}

/// What one has and another hasn't. @param one One. @param other The other. @return It.
std::set<std::string> beyond(const std::set<std::string>& one, const std::set<std::string>& other) {
	std::set<std::string> made;
	std::ranges::set_difference(one, other, std::inserter(made, made.end()));
	return made;
}

/// A contract with one model. @param model The model. @return It.
contract::Contract contractWith(contract::Model model) {
	contract::Contract made;
	made.server = "shop";
	made.role = "anyone";
	made.models.push_back(std::move(model));
	return made;
}

} // namespace

TEST_CASE("graphql schema: the guest's, beside the one the RFC's prototype has") {
	const std::set<std::string> derived = membersOf(write(*schemaFor("guest")));
	const std::set<std::string> prototype = membersOf(
	    textOf(std::string(AFFRESCOUI_RFCS) + "/prototypes/0009-client-server/osteria/contract/guest.schema.graphql"));
	REQUIRE(prototype.size() > 50);
	// What can be refused by itself is null then, and leaves the rest of the answer: the fields of Query, Mutation and
	// Subscription, the record a command answers with, and a reference, whose record may be one the guest may not see
	CHECK(beyond(prototype, derived) ==
	      std::set<std::string>{"CancelLinePayload.order: Order!", "Line.dish: Dish!", "Line.order: Order!",
	                            "Mutation.cancelLine(input: CancelLineInput!): CancelLinePayload!",
	                            "Mutation.payBill: PayBillPayload!",
	                            "Mutation.placeOrder(input: PlaceOrderInput!): PlaceOrderPayload!",
	                            "PayBillPayload.order: Order!", "PlaceOrderPayload.order: Order!",
	                            "Query.menu(course: Course): [Dish!]!", "Subscription.menu(course: Course): [Dish!]!",
	                            "PlaceOrderLine.count: Int"}); // the example's server came to need a count since
	CHECK(beyond(derived, prototype) ==
	      std::set<std::string>{
	          "CancelLinePayload.order: Order", "Line.dish: Dish", "Line.order: Order",
	          "Mutation.cancelLine(input: CancelLineInput!): CancelLinePayload", "Mutation.payBill: PayBillPayload",
	          "Mutation.placeOrder(input: PlaceOrderInput!): PlaceOrderPayload", "PayBillPayload.order: Order",
	          "PlaceOrderPayload.order: Order", "Query.menu(course: Course): [Dish!]",
	          "Subscription.menu(course: Course): [Dish!]", "PlaceOrderLine.count: Int!",
	          "Line.price: Int!", // a line has since kept the price it was ordered at
			  // the token of `undo` has somewhere to go
	          "Mutation.undo(token: ID!): UndoPayload", "UndoPayload.done: Boolean!", "type UndoPayload {"});
}

TEST_CASE("graphql schema: it says nothing of what a role isn't offered, and is the same text each time") {
	const std::string guest = write(*schemaFor("guest"));
	for(const char* hidden :
	    {"left", "hidden", "Table", "Member", "Day", "setPrice", "moveLine", "kitchenBoard", "neverOversell"})
		CHECK_MESSAGE(!guest.contains(hidden), hidden);
	CHECK(guest == write(*schemaFor("guest")));
	CHECK(write(*schemaFor("owner")).contains("type Member implements Node {"));
	CHECK(schemaFor("guest")->root(Operation::Kind::Mutation) != nullptr);
	CHECK(schemaFor("guest")->record("days") == nullptr);
}

TEST_CASE("graphql schema: enums and nested objects take their names from where they are, none twice") {
	const json size = {{"type", "enum"}, {"values", {"small", "extra-large", "extraLarge", "3xl"}}};
	const json state = {{"type", "enum"}, {"values", {"on", "off"}}};
	contract::Model model;
	model.name = "queries";
	model.one = "query";
	model.about = "Has a \"quote\"\nand a line.";
	model.fields = {{"size", size},
	                {"sizes", {{"type", "list"}, {"of", size}, {"required", true}}},
	                {"state", state},
	                {"made-in", {{"type", "object"}, {"fields", {{"city", {{"type", "string"}, {"required", true}}}}}}},
	                {"parts", {{"type", "list"}, {"of", {{"type", "object"}, {"fields", {{"state", size}}}}}}},
	                {"notes", {{"type", "map"}, {"of", {{"type", "string"}}}}},
	                {"empty", {{"type", "object"}}},
	                {"secret", {{"type", "string"}, {"private", true}}},
	                {"maker", {{"type", "reference"}, {"to", "makers"}, {"required", true}}}};
	const contract::Contract contract = contractWith(model);
	const std::string text = write(schemaOf(contract));
	for(const char* line :
	    {"type Query2 implements Node {", "  size: Size\n", "  sizes: [Size!]!\n", "enum Query2State {\n  ON\n  OFF\n}",
	     "  EXTRA_LARGE\n  EXTRA_LARGE2\n  _3XL\n", "  madeIn: Query2MadeIn\n",
	     "type Query2MadeIn {\n  city: String!\n}", "  parts: [Query2Part!]\n", "  notes: JSON\n", "  empty: JSON\n",
	     "  secret: String\n", "  maker: ID\n", "\"\"\"\nHas a \"quote\"\nand a line.\n\"\"\""})
		CHECK_MESSAGE(text.contains(line), line << "\n" << text);
	CHECK_FALSE(write(schemaOf(contract, true)).contains("secret"));
}

TEST_CASE("graphql schema: a role that is offered nothing has a schema that says so") {
	contract::Contract nothing;
	nothing.server = "shop";
	nothing.role = "nobody";
	const Schema schema = schemaOf(nothing);
	CHECK(schema.root(Operation::Kind::Query) != nullptr);
	CHECK(schema.root(Operation::Kind::Mutation) == nullptr);
	CHECK(schema.root(Operation::Kind::Subscription) == nullptr);
	CHECK(test::wrongs("mutation{a}", std::make_shared<const Schema>(schema)).front().message ==
	      "There is no mutation here.");
}

TEST_CASE("graphql schema: defaults are written as a document writes them") {
	contract::Contract made;
	made.server = "shop";
	made.role = "anyone";
	contract::Query query;
	query.name = "find";
	query.arguments = {
	    {"course", {{"type", "enum"}, {"values", {"main", "drink"}}, {"default", "main"}}, ""},
	    {"all", {{"type", "list"}, {"of", {{"type", "enum"}, {"values", {"x"}}}}, {"default", {"x"}}}, ""},
	    {"near", {{"type", "object"}, {"fields", {{"a-b", {{"type", "integer"}}}}}, {"default", {{"a-b", 3}}}}, ""},
	    {"since", {{"type", "dateTime"}, {"required", true}, {"default", 1800041400000}}, ""}};
	made.queries.push_back(query);
	CHECK(write(schemaOf(made))
	          .contains("find(course: Course = MAIN, all: [All!] = [X], near: FindNear = {aB: 3}, since: "
	                    "DateTime! = \"2027-01-15T19:30:00Z\"): JSON"));
}

} // namespace affresco::graphql
