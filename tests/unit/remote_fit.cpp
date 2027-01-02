/// @file
/// Whether what a client asks still fits another contract of its server (affresco::remote::Fit).

#include "affresco/remote/Fit.hpp"

#include <doctest/doctest.h>

#include <functional>
#include <optional>
#include <string>

using namespace affresco;
using remote::Contract;
using remote::Fit;

namespace {

/// A small library's contract for its readers. @param change What is different in it, or empty. @return It.
Contract library(const std::function<void(json&)>& change = {}) {
	json document = json::parse(R"({
		"format": "affrescoui-contract", "version": 1, "server": "library", "role": "reader", "commit": "c1",
		"models": {
			"books": {"one": "book", "fields": {"title": {"type": "string"}, "pages": {"type": "integer"},
			                                    "author": {"type": "reference", "to": "people"}}},
			"people": {"one": "person", "fields": {"name": {"type": "string"}}}},
		"queries": {
			"shelf": {"returns": {"type": "list", "of": "book"}, "arguments": {"kind": {"type": "string"}}},
			"count": {"returns": {"type": "integer"}}},
		"commands": {"borrow": {"returns": "book", "arguments": {
			"book": {"type": "reference", "to": "books", "required": true}, "weeks": {"type": "integer"}}}},
		"topics": {"returned": {"fields": {"title": {"type": "string"}}}}})");
	if(change) change(document);
	return {std::move(document), "contract"};
}

/// Says what fits of a client that reads titles and their authors' names of one kind, and borrows.
struct Reader {
	/// Compares. @param change What the library changes.
	explicit Reader(const std::function<void(json&)>& change) : is(library(change)) {}

	/// Why its query doesn't fit. @return It, or "".
	[[nodiscard]] std::string shelf() const {
		const json pull = json::array({"title", {{"author", {"name"}}}});
		return fit.query("shelf", {{"kind", "{{state.kind}}"}}, pull).value_or("");
	}
	/// Why its command doesn't. @param read Whether it reads the answer. @return It, or "".
	[[nodiscard]] std::string borrow(bool read = false) const {
		return fit.command("borrow", json{{"book", "{{book.id}}"}}, read).value_or("");
	}

	Contract was = library(); ///< The contract it was written for.
	Contract is;              ///< The one the library gives.
	Fit fit{was, is};         ///< Both, compared.
};

} // namespace

TEST_CASE("remote fit: what is added, and what this client doesn't use, changes nothing for it") {
	const Reader reader([](json& library) {
		library["models"]["books"]["fields"]["shelf"] = {{"type", "string"}};
		library["models"]["books"]["fields"].erase("pages"); // nobody reads it here
		library["queries"]["shelf"]["arguments"]["language"] = {{"type", "string"}};
		library["queries"].erase("count");
		library["commands"]["borrow"]["arguments"].erase("weeks");
		library["commands"]["extend"] = json::object();
	});
	CHECK(reader.shelf() == "");
	CHECK(reader.borrow() == "");
	CHECK_FALSE(reader.fit.topic("returned"));
	CHECK(reader.borrow(true) == R"(library does "borrow" otherwise now: "pages" is no longer given.)");
	CHECK(reader.fit.command("borrow", std::nullopt, false).value_or("").contains(R"(no longer takes "weeks")"));
	CHECK(reader.fit.query("count", nullptr, nullptr) == R"(library no longer answers "count".)");
}

TEST_CASE("remote fit: a value in another form doesn't fit, wherever it is read or given") {
	const auto after = [](const std::function<void(json&)>& change) { return Reader(change).shelf(); };
	CHECK(after([](json& library) { library["models"]["books"]["fields"]["title"] = {{"type", "integer"}}; }) ==
	      R"(library answers "shelf" otherwise now: "title" was a text, and is a whole number.)");
	CHECK(
	    after([](json& library) { library["models"]["people"]["fields"].erase("name"); }).contains(R"("name" is no)"));
	CHECK(after([](json& library) { library["models"]["books"]["fields"].erase("author"); }).contains("author"));
	CHECK(after([](json& library) { library["queries"]["shelf"]["returns"] = "book"; }).contains("it gives one"));
	CHECK(after([](json& library) { library["queries"]["shelf"]["arguments"].erase("kind"); }).contains("\"kind\""));
	CHECK(after([](json& library) {
		      library["queries"]["shelf"]["arguments"]["language"] = {{"type", "string"}, {"required", true}};
	      }).contains(R"(it needs "language" now)"));
	CHECK(after([](json& library) { library["queries"] = json::object(); }) == R"(library no longer answers "shelf".)");

	const Reader counted([](json& library) { library["queries"]["count"]["returns"] = {{"type", "string"}}; });
	CHECK(counted.fit.query("count", nullptr, nullptr).has_value());
}

TEST_CASE("remote fit: a command asks no more than the client gives, and a topic tells what it told") {
	CHECK(Reader([](json& library) {
		      library["commands"]["borrow"]["arguments"]["card"] = {{"type", "string"}, {"required", true}};
	      }).borrow() == R"(library does "borrow" otherwise now: it needs "card" now.)");
	CHECK(Reader([](json& library) { library["commands"]["borrow"]["arguments"]["book"]["to"] = "people"; })
	          .borrow()
	          .contains("another kind of record"));
	// A number takes what a whole number did; the other way round, a fraction would be refused
	CHECK(Reader([](json& library) {
		      library["commands"]["borrow"]["arguments"]["weeks"] = {{"type", "number"}};
	      }).fit.command("borrow", std::nullopt, false) == std::nullopt);
	CHECK(Reader([](json& library) { library["commands"] = json::object(); }).borrow() ==
	      R"(library no longer does "borrow".)");
	const Reader quiet([](json& library) { library["topics"]["returned"]["fields"] = json::object(); });
	CHECK(quiet.fit.topic("returned") == R"(library tells of "returned" otherwise now: "title" is no longer given.)");
}
