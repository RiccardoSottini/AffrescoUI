/// @file
/// A contract as a client reads it (affresco::remote::Contract): what a client writes is checked against it, and the
/// name that is wrong is said with its place.

#include "affresco/remote/Contract.hpp"

#include <doctest/doctest.h>

#include <string>

using namespace affresco;
using remote::Contract;

namespace {

/// A small library's contract for its readers.
/// @return It.
json library() {
	return json::parse(R"({
		"format": "affrescoui-contract", "version": 1, "server": "library", "role": "reader", "commit": "c1",
		"models": {
			"books": {"one": "book", "fields": {"title": {"type": "string"}, "pages": {"type": "integer"}},
			          "has": {"loans": {"type": "many", "of": "loans"}}},
			"loans": {"one": "loan", "fields": {"book": {"type": "reference", "to": "books"}, "until": {"type": "date"}}}},
		"queries": {
			"shelf": {"about": "The books.", "returns": {"type": "list", "of": "book"},
			          "arguments": {"kind": {"type": "enum", "values": ["novel", "poetry"]}}},
			"myLoan": {"returns": "loan", "pull": ["until", {"book": ["title"]}]}},
		"commands": {"borrow": {"about": "Lends a book.", "returns": "loan", "arguments": {
			"book": {"type": "reference", "to": "books", "required": true},
			"weeks": {"type": {"type": "integer", "minimum": 1, "maximum": 4}, "description": "How long."}}}},
		"topics": {"returned": {"about": "A book is back.", "fields": {"title": {"type": "string"}}}},
		"rules": {"oneAtATime": "A reader has one book at a time."}})");
}

/// What a check says. @param check It. @return The error's text, or "".
template <typename Check> std::string said(const Check& check) {
	try {
		check();
	} catch(const DocumentError& error) {
		return error.what();
	}
	return "";
}

} // namespace

TEST_CASE("remote contract: names are found, and what isn't a contract is refused") {
	const Contract contract(library(), "contract");
	CHECK(contract.role() == "reader");
	CHECK(contract.names("queries") == std::vector<std::string>{"shelf", "myLoan"});
	CHECK(Contract::about(*contract.command("borrow")) == "Lends a book.");
	CHECK(contract.query("borrow") == nullptr);
	CHECK_FALSE(Contract().given());
	CHECK(said([] { Contract({{"format", "affrescoui-screen"}}, "c"); }).starts_with("c: expected a contract"));
	json wrong = library();
	wrong["queries"]["a.b"] = json::object();
	CHECK(said([&] { Contract(wrong, "c"); }).starts_with("c.queries: a name"));
}

TEST_CASE("remote contract: arguments are checked by name, by need and by type") {
	const Contract contract(library(), "contract");
	const json& borrow = *contract.command("borrow");
	const auto with = [&](const json& given) { return said([&] { Contract::checkArguments(borrow, given, "with"); }); };
	CHECK(with({{"book", "b1"}, {"weeks", 2}}).empty());
	CHECK(with({{"book", "{{state.book}}"}, {"weeks", "{{state.weeks}}"}}).empty()); // worked out later
	CHECK(with(nullptr) == "with.book: it is needed");
	CHECK(with({{"bok", "b1"}}).starts_with("with.bok: there is no such name (there are book, weeks)"));
	CHECK(with({{"book", 3}}) == "with.book: expected a text");
	CHECK(with({{"book", "b1"}, {"weeks", 9}}) == "with.weeks: at most 4");
	CHECK(said([&] { Contract::checkArguments(*contract.query("shelf"), {{"kind", "prose"}}, "with"); }) ==
	      "with.kind: expected one of novel, poetry");
}

TEST_CASE("remote contract: a pull asks only for what the query gives") {
	const Contract contract(library(), "contract");
	const auto pull = [&](const char* query, const json& asked) {
		return said([&] { contract.checkPull(*contract.query(query), asked, "pull"); });
	};
	CHECK(pull("shelf", {"title", "id"}).empty());
	CHECK(pull("shelf", {"titel"}).starts_with(R"(pull.titel: the answer has no "titel" (it gives title, pages))"));
	CHECK(pull("myLoan", {"until", {{"book", {"title"}}}}).empty());
	CHECK(pull("myLoan", json::array({{{"book", {"pages"}}}})).starts_with("pull.book.pages"));
	CHECK(pull("myLoan", "until").starts_with("pull: expected a list"));
}

TEST_CASE("remote contract: a query's answer has a shape for the checker") {
	const Contract contract(library(), "contract");
	const json shelf = contract.shapeOf(*contract.query("shelf"), nullptr);
	CHECK(shelf["type"] == "array");
	CHECK(shelf["items"]["properties"].size() == 3); // the id too
	const json loan = contract.shapeOf(*contract.query("myLoan"), nullptr);
	CHECK(loan["properties"]["book"]["properties"].contains("title"));
	CHECK_FALSE(loan["properties"]["book"]["properties"].contains("pages"));
}
