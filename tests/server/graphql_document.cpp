/// @file
/// GraphQL documents, read: what each part becomes, what isn't one, and every limit.

#include <affresco/graphql/Document.hpp>

#include <doctest/doctest.h>

#include <optional>
#include <string>

namespace affresco::graphql {

namespace {

/// Reads a document that can't be. @param text It. @return Why not.
SyntaxError wrong(const std::string& text) {
	try {
		(void)parse(text);
	} catch(const SyntaxError& error) {
		return error;
	}
	FAIL(text.substr(0, 200));
	return {"", {}};
}

/// A text, many times. @param text It. @param times How often. @return It.
std::string many(const std::string& text, std::size_t times) {
	std::string all;
	for(std::size_t i = 0; i < times; ++i) all += text;
	return all;
}

/// The value of the first argument of a document's first field. @param written The value as written. @return It.
Value valueOf(const std::string& written) {
	return parse("{a(b: " + written + ")}").operations.at(0).selections.at(0).arguments.at(0).value;
}

} // namespace

TEST_CASE("graphql document: an operation, its variables, its selection and its fragments") {
	const Document read = parse(R"(
		# what a table has ordered
		query Order($course: [Course!]! = [MAIN], "how many" $first: Int @a) @b(c: 1) {
			table: tableOrder(course: $course, first: $first) @include(if: true) { ...Rest, ... on Order { id } ... { total } }
		}
		"What is left"
		fragment Rest on Order @skip(if: false) { state })");
	REQUIRE(read.operations.size() == 1);
	const Operation& operation = read.operations[0];
	CHECK(operation.name == "Order");
	CHECK(operation.kind == Operation::Kind::Query);
	CHECK(operation.at == Location{3, 3});
	REQUIRE(operation.variables.size() == 2);
	CHECK(operation.variables[0].type.text() == "[Course!]!");
	CHECK(operation.variables[0].type.named() == "Course");
	CHECK(operation.variables[0].defaultValue.value_or(Value{}).items.at(0).text == "MAIN");
	CHECK(operation.variables[1].directives.at(0).name == "a");
	CHECK(operation.directives.at(0).arguments.at(0).name == "c");
	const Selection& field = operation.selections.at(0);
	CHECK(field.key() == "table");
	CHECK(field.name == "tableOrder");
	CHECK(field.arguments.at(1).value.kind == Value::Kind::Variable);
	CHECK(field.directives.at(0).arguments.at(0).value.truth);
	REQUIRE(field.selections.size() == 3);
	CHECK(field.selections[0].kind == Selection::Kind::Spread);
	CHECK(field.selections[1].on == "Order");
	CHECK(field.selections[2].on.empty());
	REQUIRE(read.fragment("Rest") != nullptr);
	CHECK(read.fragment("Rest")->on == "Order");
	CHECK(read.fragment("rest") == nullptr);
	CHECK(parse("{a} mutation{b} subscription S{c}").operations.size() == 3);
}

TEST_CASE("graphql document: values") {
	CHECK(valueOf("-12").text == "-12");
	CHECK(valueOf("1.5e-3").kind == Value::Kind::Float);
	CHECK(valueOf("0").kind == Value::Kind::Int);
	CHECK(valueOf("null").kind == Value::Kind::Null);
	CHECK(valueOf("MAIN").kind == Value::Kind::Enum);
	CHECK(valueOf("[[], {a: {}}]").items.at(1).fields.at(0).first == "a");
	CHECK(valueOf(R"("a\n\"\\\/\u00e8 \u{1F35D} \uD83C\uDF5D")").text ==
	      "a\n\"\\/\xC3\xA8 \xF0\x9F\x8D\x9D \xF0\x9F\x8D\x9D");
	CHECK(valueOf(R"("")").text.empty());
	CHECK(valueOf("\"\"\"\n    two\n      lines \\\"\"\"\n\n  \"\"\"").text == "two\n  lines \"\"\"");
	CHECK(valueOf("\"\"\"\"\"\"").text.empty());
}

TEST_CASE("graphql document: what isn't one says where") {
	for(const char* text : {"",
	                        "   # nothing",
	                        "{",
	                        "{}",
	                        "{a",
	                        "{a(}",
	                        "{a()}",
	                        "{a(b)}",
	                        "{a(b:)}",
	                        "{a(b: $)}",
	                        "{a b: }",
	                        "query",
	                        "query($a) {b}",
	                        "query($a: Int = $b) {c}",
	                        "query() {c}",
	                        "fragment on on A {b}",
	                        "fragment A {b}",
	                        "{...}",
	                        "{... on}",
	                        "hello",
	                        "{a} }",
	                        "{a(b: 01)}",
	                        "{a(b: 1a)}",
	                        "{a(b: 1.)}",
	                        "{a(b: -)}",
	                        "{a(b: 1e)}",
	                        "{a(b: \"x)}",
	                        "{a(b: \"x\n\")}",
	                        R"({a(b: "\x")})",
	                        R"({a(b: "\u12")})",
	                        R"({a(b: "\uD800")})",
	                        R"({a(b: "\uDC00")})",
	                        R"({a(b: "\uD800\u0041")})",
	                        R"({a(b: "\u{110000}")})",
	                        R"({a(b: "\u{D800}")})",
	                        R"({a(b: "\u{}")})",
	                        R"({a(b: """x)})",
	                        "{a..b}",
	                        "{a(b: [1)}",
	                        "{a(b: {c 1})}",
	                        "{\x01}",
	                        "{a ? b}"})
		CHECK_FALSE(wrong(text).limit());
	CHECK(wrong("{\n  a(b: ?)\n}").at() == Location{2, 8});
	CHECK(wrong("{\r\n a(\r b: ?)}").at() == Location{3, 5});
	CHECK(std::string(wrong("type Dish { id: ID! }").what()).contains("describes a schema"));
}

TEST_CASE("graphql document: every limit is kept, and the most it allows is read") {
	CHECK(parse("{a}" + std::string(Limits::bytes - 3, ' ')).operations.size() == 1);
	CHECK(wrong("{a}" + std::string(Limits::bytes - 2, ' ')).limit());
	CHECK(parse("{" + many("a ", Limits::tokens - 2) + "}").operations[0].selections.size() == Limits::tokens - 2);
	CHECK(wrong("{" + many("a ", Limits::tokens - 1) + "}").limit());
	const auto nested = [](std::size_t levels) { return many("{a", levels) + many("}", levels); };
	CHECK(parse(nested(Limits::nesting)).operations.size() == 1);
	CHECK(wrong(nested(Limits::nesting + 1)).limit());
	CHECK(wrong("{a(b: " + many("[", 1000) + ")}").limit());
	CHECK(wrong("query($a: " + many("[", 1000) + "Int) {b}").limit());
	CHECK(parse(many("query A{b}", Limits::definitions)).operations.size() == Limits::definitions);
	CHECK(wrong(many("query A{b}", Limits::definitions + 1)).limit());
	CHECK(parse("query(" + many("$a: Int ", Limits::variables) + "){b}").operations.size() == 1);
	CHECK(wrong("query(" + many("$a: Int ", Limits::variables + 1) + "){b}").limit());
	CHECK(valueOf(std::string(Limits::numberLength, '1')).text.size() == Limits::numberLength);
	CHECK(wrong("{a(b: " + std::string(Limits::numberLength + 1, '1') + ")}").limit());
}

} // namespace affresco::graphql
