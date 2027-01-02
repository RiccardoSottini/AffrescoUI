/// @file
/// Documents checked against the schema of the example's guest: what is refused, where, and what isn't.

#include "Graph.hpp"

#include <affresco/graphql/Validation.hpp>

#include <doctest/doctest.h>

#include <string>

namespace affresco::graphql {

using test::ready;
using test::wrongs;

namespace {

/// A document and a part of what is said of it.
struct Wrong {
	const char* text; ///< The document.
	const char* said; ///< Part of its first error.
};

/// A text, many times. @param text It. @param times How often. @return It.
std::string many(const std::string& text, std::size_t times) {
	std::string all;
	for(std::size_t i = 0; i < times; ++i) all += text;
	return all;
}

} // namespace

TEST_CASE("graphql validation: a document that can't be answered says why") {
	const std::vector<Wrong> cases = {
	    {"{menu}", "Say what to take of Query.menu"},
	    {"{menu{name{x}}}", "Nothing is taken of Dish.name"},
	    {"{menu{left}}", "no \"left\" in Dish"},
	    {"{days{id}}", "no \"days\" in Query"},
	    {"mutation{setPrice(input: {dish: \"a\", price: 1}){dish{id}}}", "no \"setPrice\""},
	    {"{menu(kind: MAIN){id}}", "no \"kind\" to give to Query.menu"},
	    {"{menu(course: MAIN, course: MAIN){id}}", "given twice"},
	    {"{menu(course: main){id}}", "Expected Course here"},
	    {"{menu(course: \"MAIN\"){id}}", "Expected Course here"},
	    {"{node{id}}", "needs \"id\", ID!"},
	    {"{node(id: null){id}}", "not null"},
	    {"{node(id: 1.5){id}}", "Expected ID! here"},
	    {"{node(id: \"a\"){name}}", "no \"name\" in Node"},
	    {"mutation{placeOrder{undo}}", "needs \"input\", PlaceOrderInput!"},
	    {"mutation{placeOrder(input: {}){undo}}", "PlaceOrderInput needs \"lines\""},
	    {"mutation{placeOrder(input: 3){undo}}", "an object"},
	    {"mutation{placeOrder(input: {lines: [{dish: \"a\", count: 2147483648}]}){undo}}", "Expected Int! here"},
	    {"mutation{placeOrder(input: {lines: [{dish: \"a\", count: 1, table: 3}]}){undo}}",
		 "no \"table\" in PlaceOrderLine"},
	    {R"(mutation{placeOrder(input: {lines: [{dish: "a", dish: "b", count: 1}]}){undo}})", "given twice"},
	    {"mutation{placeOrder(input: {lines: [{dish: \"a\", count: 1}, null]}){undo}}", "not null"},
	    {"query A{menu{id}} query A{menu{id}}", "Two operations"},
	    {"{menu{id}} query A{menu{id}}", "no name"},
	    {"{menu{...F}} fragment F on Dish{id} fragment F on Dish{id}", "Two fragments"},
	    {"{menu{...F}}", "no fragment \"F\""},
	    {"{menu{id}} fragment F on Dish{id}", "isn't used"},
	    {"{menu{...F}} fragment F on Staff{id}", "no type \"Staff\""},
	    {"{menu{...F}} fragment F on Course{id}", "Nothing is taken of Course"},
	    {"{menu{...on Order{id}}}", "Dish is never Order"},
	    {"{menu{...F}} fragment F on Dish{...G} fragment G on Dish{...F}", "spreads itself"},
	    {"{menu{id @loud}}", "no directive \"@loud\""},
	    {"{menu{id @deprecated}}", "can't be here"},
	    {"query @include(if: true){menu{id}}", "can't be here"},
	    {"{menu{id @skip}}", "needs \"if\""},
	    {"{menu{id @skip(if: true) @skip(if: true)}}", "is here twice"},
	    {"{menu{id @skip(if: \"no\")}}", "Expected Boolean! here"},
	    {"query($c: Course, $c: Course){menu(course: $c){id}}", "Two variables"},
	    {"query($c: Kind){menu(course: $c){id}}", "no type \"Kind\""},
	    {"query($c: Dish){menu(course: $c){id}}", "can't be given"},
	    {"query($c: Course){menu{id}}", "isn't used"},
	    {"{menu(course: $c){id}}", "isn't declared"},
	    {"query($c: String){menu(course: $c){id}}", "\"$c\" is String"},
	    {"query($c: ID){node(id: $c){id}}", "and ID! is wanted"},
	    {"query($c: [ID!]){node(id: $c){id}}", "and ID! is wanted"},
	    {"query($c: Course = 3){menu(course: $c){id}}", "Expected Course"},
	    {"{menu{x: name x: price}}", "would be both Dish.name and Dish.price"},
	    {"{menu(course: MAIN){id} menu(course: DRINK){id}}", "would be both"},
	    {"{menu(course: MAIN){id} menu{id}}", "would be both"},
	    {"{node(id: \"a\"){...on Dish{x: name} ...on Order{x: table}}}", "would be both"},
	    {"subscription{menu{id} tableOrder{id}}", "one thing"},
	    {"subscription{__typename}", "something that changes"},
	    {"subscription($a: Boolean!){menu @skip(if: $a){id}}", "isn't left out"},
	    {"{tableOrder{table}}", "tableOrder doesn't give Order.table"},
	    {"{tableOrder{lines{dish{course}}}}", "tableOrder doesn't give Dish.course"},
	    {"{tableOrder{lines{order{id}}}}", "tableOrder doesn't give Line.order"},
	    {"{node(id: \"a\"){...on Order{lines{id}}}}", "node doesn't give Order.lines"},
	    {"{node(id: \"a\"){...on Line{dish{name}}}}", "node doesn't give Dish.name"},
	    {"mutation{payBill{order{lines{id}}}}", "payBill doesn't give Order.lines"},
	};
	for(const Wrong& one : cases) {
		const std::vector<Error> errors = wrongs(one.text);
		REQUIRE_MESSAGE(!errors.empty(), one.text);
		CHECK_MESSAGE(errors.front().message.contains(one.said), one.text << "\n  " << errors.front().message);
		CHECK_MESSAGE(!errors.front().locations.empty(), one.text);
	}
}

TEST_CASE("graphql validation: what is right is let through") {
	for(const char* text : {"{__typename menu{__typename id}}", "{menu{...F ...F}} fragment F on Dish{name}",
	                        "{menu{...on Node{id}}}", "{menu(course: null){id}}",
	                        "query($c: Course = MAIN){menu(course: $c){id}}", "query($i: ID = \"a\"){node(id: $i){id}}",
	                        "mutation($l: [PlaceOrderLine!]!){placeOrder(input: {lines: $l}){undo}}",
	                        "mutation{placeOrder(input: {lines: {dish: \"a\", count: 1}}){undo}}",
	                        "{node(id: 3){...on Dish{x: name} ...on Line{dish{id __typename} order{id}}}}",
	                        "{menu{a: name b: name a: name}}", "{tableOrder{id lines{dish{id}}}}",
	                        "subscription{lineReady{table}}", "{menu(course: MAIN){id} menu(course: MAIN){name}}",
	                        "mutation{a: payBill{order{id}} b: payBill{order{total}}}"}) {
		const std::vector<Error> errors = wrongs(text);
		CHECK_MESSAGE(errors.empty(), text << "\n  " << (errors.empty() ? "" : errors.front().message));
	}
}

TEST_CASE("graphql validation: what an operation asks for is bounded, its fragments put in") {
	const auto limited = [](const std::string& text) {
		const std::vector<Error> errors = wrongs(text);
		REQUIRE_MESSAGE(!errors.empty(), text.substr(0, 100));
		CHECK_MESSAGE(errors.front().refusal.kind == server::RefusalKind::Limit, errors.front().message);
	};
	CHECK(wrongs("{menu{" + many("name ", Limits::fields - 1) + "}}").empty());
	limited("{menu{" + many("name ", Limits::fields) + "}}");
	std::string named;
	for(std::size_t i = 0; i < Limits::aliases; ++i) named += "a" + std::to_string(i) + ": name ";
	CHECK(wrongs("{menu{" + named + "}}").empty());
	limited("{menu{" + named + " more: name}}");
	CHECK(wrongs("{" + many("menu{id} ", Limits::rootFields) + "}").empty());
	limited("{" + many("menu{id} ", Limits::rootFields + 1) + "}");
	limited("{menu{" + many("...on Dish{", 26) + "id" + many("}", 26) + "}}" + "" + many(" ", 1) +
	        "query B{menu{...A0}}" + [] {
		        std::string chain;
		        for(int i = 0; i < 40; ++i)
			        chain +=
			            "fragment A" + std::to_string(i) + " on Dish{...on Dish{...A" + std::to_string(i + 1) + "}}";
		        return chain + "fragment A40 on Dish{id}";
	        }());
	std::string doubling = "{menu{...F0}}"; // two of the next one each: 2 to the 40th fields
	for(int i = 0; i < 40; ++i) {
		const std::string next = "...F" + std::to_string(i + 1);
		doubling.append("fragment F").append(std::to_string(i)).append(" on Dish{");
		doubling.append(next).append(" ").append(next).append("}");
	}
	limited(doubling + "fragment F40 on Dish{name}");
	const auto describing = [](std::size_t levels) {
		return "{__type(name: \"Dish\"){" + many("ofType{", levels) + "name" + many("}", levels) + "}}";
	};
	CHECK(wrongs(describing(18)).empty());
	limited(describing(19));
	std::string errors = "{";
	for(int i = 0; i < 100; ++i) errors += "no" + std::to_string(i) + " ";
	CHECK(wrongs(errors + "}").size() == Limits::errors);
}

TEST_CASE("graphql validation: a document says what of the program it uses") {
	const auto prepared = ready("query($c: Course){menu(course: $c){...D}} fragment D on Dish{name price}");
	CHECK(prepared->parts == std::set<std::string>{"/models/dishes/fields/name", "/models/dishes/fields/price",
	                                               "/queries/menu", "/queries/menu/arguments/course"});
	const auto placing = ready("mutation($i: PlaceOrderInput!){placeOrder(input: $i){order{total}}}");
	CHECK(placing->parts.contains("/commands/placeOrder"));
	CHECK(placing->parts.contains("/commands/placeOrder/arguments/lines"));
	CHECK(placing->parts.contains("/commands/placeOrder/arguments/lines/of/fields/dish"));
	CHECK(placing->parts.contains("/models/orders/fields/total"));
	CHECK(ready("{__schema{types{name}}}")->parts.empty());
}

} // namespace affresco::graphql
